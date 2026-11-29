#include "tecflix/users/storage/postgres_user_repository.hpp"

#include <gtest/gtest.h>
#include <pqxx/pqxx>

#include <limits>

#include "tecflix/users/domain/user_error.hpp"

namespace tecflix::users {
namespace {

UserRecord Draft(std::string name) {
  UserRecord user;
  user.username = name;
  user.email = name + "@example.test";
  user.password_hash.fill(0xab);
  user.salt.fill(0xef);
  user.quota_bytes = 100;
  user.created_at = 123;
  return user;
}

TEST(PostgresRepository, PersistsUpdatesAndSoftDeletesWithoutOverwritingQuota) {
  PostgresUserRepository repo;
  ASSERT_TRUE(repo.Ready());
  auto draft = Draft("Ada");
  auto inserted = repo.Create(draft);
  ASSERT_EQ(inserted.status, WriteStatus::kSuccess);
  ASSERT_TRUE(inserted.user);
  auto original = repo.FindByUsername("aDA");
  ASSERT_TRUE(original);
  EXPECT_EQ(original->password_hash, draft.password_hash);
  EXPECT_EQ(original->salt, draft.salt);
  EXPECT_EQ(original->created_at, 123);
  EXPECT_EQ(repo.Apply(original->id, "ada-reserve", 80).used_bytes, 80);
  original->username = "AdaNueva";
  EXPECT_EQ(repo.Update(*original), WriteStatus::kSuccess);
  EXPECT_FALSE(repo.FindByUsername("Ada"));

  ProfilePatch patch;
  patch.email = "AdaNueva@example.test";
  patch.password_hash = draft.password_hash;
  patch.salt = draft.salt;
  (*patch.password_hash)[0] = 0x78;
  auto updated = repo.ApplyProfilePatch(original->id, patch);
  ASSERT_TRUE(updated.user);
  EXPECT_EQ(updated.user->email, *patch.email);
  EXPECT_EQ(updated.user->password_hash, *patch.password_hash);
  EXPECT_EQ(updated.user->used_bytes, 80);
  EXPECT_EQ(updated.user->quota_bytes, 100);
  EXPECT_TRUE(repo.Remove(original->id));
  EXPECT_FALSE(repo.Remove(original->id));
  EXPECT_FALSE(repo.FindById(original->id));
  EXPECT_FALSE(repo.FindByUsername("AdaNueva"));
  EXPECT_EQ(repo.Update(*original), WriteStatus::kNotFound);
  EXPECT_EQ(repo.ApplyProfilePatch(original->id, patch).status, WriteStatus::kNotFound);
  EXPECT_EQ(repo.Create(draft).status, WriteStatus::kSuccess);
}

TEST(PostgresRepository, MapsConflictsAndRejectsInvalidRecords) {
  PostgresUserRepository repo;
  auto first = repo.Create(Draft("Grace"));
  auto second = repo.Create(Draft("Lin"));
  ASSERT_TRUE(first.user);
  ASSERT_TRUE(second.user);
  auto duplicate = Draft("GRACE");
  EXPECT_EQ(repo.Create(duplicate).status, WriteStatus::kUsernameTaken);
  duplicate.username = "Otra";
  EXPECT_EQ(repo.Create(duplicate).status, WriteStatus::kEmailTaken);
  duplicate.id = second.user->id;
  EXPECT_EQ(repo.Update(duplicate), WriteStatus::kEmailTaken);
  ProfilePatch patch;
  patch.username = "GRACE";
  EXPECT_EQ(repo.ApplyProfilePatch(duplicate.id, patch).status, WriteStatus::kUsernameTaken);
  patch.username = std::string(UserRecord::kUsernameSize + 1, 'a');
  EXPECT_THROW(repo.ApplyProfilePatch(duplicate.id, patch), std::invalid_argument);
  patch.username.reset();
  patch.email = std::string(UserRecord::kEmailSize + 1, 'a');
  EXPECT_THROW(repo.ApplyProfilePatch(duplicate.id, patch), std::invalid_argument);
  patch.email.reset();
  patch.salt = duplicate.salt;
  EXPECT_THROW(repo.ApplyProfilePatch(duplicate.id, patch), std::invalid_argument);
  duplicate.deleted = true;
  EXPECT_THROW(repo.Update(duplicate), std::invalid_argument);
  duplicate.quota_bytes = std::numeric_limits<std::uint64_t>::max();
  EXPECT_THROW(repo.Create(duplicate), std::out_of_range);
  duplicate.username = std::string(UserRecord::kUsernameSize + 1, 'a');
  EXPECT_THROW(repo.Create(duplicate), std::invalid_argument);
  EXPECT_THROW(repo.FindById(std::numeric_limits<std::uint64_t>::max()), std::out_of_range);
}

TEST(PostgresRepository, MapsQuotaErrorsAndKeepsOperationsAtomic) {
  PostgresUserRepository repo;
  auto user = repo.Create(Draft("Katherine"));
  ASSERT_TRUE(user.user);
  auto id = user.user->id;
  EXPECT_EQ(repo.Apply(id, "k-reserve", 90).used_bytes, 90);
  EXPECT_EQ(repo.Apply(id, "k-reserve", 90).used_bytes, 90);
  auto error = [&](std::uint64_t account, const std::string& op, int delta, UserErrorCode code) {
    try {
      repo.Apply(account, op, delta);
      ADD_FAILURE() << "Se esperaba UserError";
    } catch (const UserError& ex) {
      EXPECT_EQ(ex.Code(), code);
    }
  };
  error(id, "k-reserve", 20, UserErrorCode::kQuotaOperationConflict);
  error(id, "k-over", 11, UserErrorCode::kQuotaExceeded);
  error(id, "k-release", -91, UserErrorCode::kReleaseExceedsUsage);
  error(id + 10000, "k-missing", 1, UserErrorCode::kUserNotFound);
  error(id, "k invalid", 1, UserErrorCode::kInvalidQuotaOperation);
  error(id, "", 1, UserErrorCode::kInvalidQuotaOperation);
  error(id, "k-zero", 0, UserErrorCode::kInvalidQuotaOperation);
  EXPECT_EQ(repo.Apply(id, "k-release", -90).used_bytes, 0);
}

}  // namespace
}  // namespace tecflix::users
