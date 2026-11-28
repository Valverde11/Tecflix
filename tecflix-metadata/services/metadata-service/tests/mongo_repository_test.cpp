#include "tecflix/metadata/mongo_video_repository.hpp"

#include <gtest/gtest.h>

#include <cstdlib>
#include <stdexcept>

namespace tecflix::metadata {
namespace {

const char* FixtureUri() {
  const char* uri = std::getenv("TECF_TEST_MONGO_URI");
  if (uri == nullptr) throw std::runtime_error("Se requiere la instancia MongoDB del fixture");
  return uri;
}

Video Movie(std::string id, std::string title, std::string owner, Visibility visibility) {
  Video video;
  video.id = std::move(id);
  video.title = std::move(title);
  video.owner_id = std::move(owner);
  video.owner_name = video.owner_id == "7" ? "Álvarez" : "Zapata";
  video.visibility = visibility;
  video.size_bytes = 320;
  video.duration_seconds = 15;
  video.tags = {"curso"};
  return video;
}

TEST(MongoRepository, PersistsCrudAndUsageAcrossInstances) {
  MongoVideoRepository first(FixtureUri(), "repository_crud");
  ASSERT_TRUE(first.Ready());
  auto video = Movie(std::string(32, 'a'), "Clase", "7", Visibility::kPrivate);
  ASSERT_TRUE(first.Insert(video));
  EXPECT_FALSE(first.Insert(video));
  MongoVideoRepository other(FixtureUri(), "repository_crud");
  auto found = other.FindById(video.id);
  ASSERT_TRUE(found);
  EXPECT_EQ(found->owner_id, video.owner_id);
  EXPECT_EQ(found->size_bytes, 320);
  video.title = "Nueva clase";
  video.genres = {"educacion"};
  ASSERT_TRUE(other.Replace(video));
  found = first.FindById(video.id);
  ASSERT_TRUE(found);
  EXPECT_EQ(found->title, video.title);
  EXPECT_EQ(found->genres, video.genres);
  EXPECT_EQ(first.Usage("7").video_count, 1);
  EXPECT_EQ(first.Usage("7").used_bytes, 320);
  EXPECT_EQ(first.Usage("99").used_bytes, 0);
  EXPECT_TRUE(other.Delete(video.id));
  EXPECT_FALSE(first.Delete(video.id));
  EXPECT_FALSE(first.Replace(video));
  EXPECT_FALSE(first.FindById(video.id));
}

TEST(MongoRepository, FiltersVisibilityAndLiteralSearchWithStablePagination) {
  MongoVideoRepository repo(FixtureUri(), "repository_queries");
  const auto literal = Movie(std::string(32, 'a'), "Árbol [1]", "7", Visibility::kPublic);
  const auto hidden = Movie(std::string(32, 'b'), "arbol [1]", "7", Visibility::kPrivate);
  const auto other = Movie(std::string(32, 'c'), "Árbol 1", "8", Visibility::kPublic);
  ASSERT_TRUE(repo.Insert(hidden));
  ASSERT_TRUE(repo.Insert(other));
  ASSERT_TRUE(repo.Insert(literal));
  VideoQuery query;
  EXPECT_EQ(repo.List(query).total, 2);
  query.viewer_id = "7";
  EXPECT_EQ(repo.List(query).total, 3);
  query.text = "[1]";
  query.tag = "curso";
  query.sort = SortField::kTitle;
  query.ascending = true;
  query.page_size = 1;
  auto page = repo.List(query);
  ASSERT_EQ(page.items.size(), 1);
  EXPECT_EQ(page.total, 2);
  EXPECT_EQ(page.items.front().id, literal.id);
  query.page = 2;
  page = repo.List(query);
  ASSERT_EQ(page.items.size(), 1);
  EXPECT_EQ(page.items.front().id, hidden.id);
  query = {};
  query.only_mine = true;
  EXPECT_THROW(repo.List(query), std::invalid_argument);
  query.viewer_id = "7";
  query.sort = SortField::kAuthor;
  EXPECT_EQ(repo.List(query).total, 2);
  query.tag = "otra";
  EXPECT_TRUE(repo.List(query).items.empty());
}

}  // namespace
}  // namespace tecflix::metadata
