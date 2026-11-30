#pragma once

#include <httplib.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>

namespace tecflix::http {

// Pool de hilos HTTP que comparten las tres APIs (optimización O3 de la V2).

// Máximo de hilos HTTP por defecto.
//
// cpp-httplib atiende cada conexión en un hilo del pool y, con keep-alive, ese hilo se
// queda bloqueado mientras la conexión espera la siguiente petición (hasta 5 s). Si hay
// más clientes conectados que hilos, las peticiones de más esperan en la cola del pool
// hasta que el cliente se rinde; nunca llegan a un manejador, así que las métricas por
// ruta no las muestran. El límite propio de httplib es 4 veces la base (60 hilos en una
// CPU de 16), y 64 clientes con keep-alive ya lo superan.
inline constexpr std::size_t kDefaultMaxThreads = 128;

// Lee TECFLIX_HTTP_MAX_THREADS (entero positivo). Si no es válido usa el valor por
// defecto y avisa por stderr. Nunca devuelve menos que base_threads.
inline std::size_t MaxThreadsFromEnv(std::size_t base_threads) {
    std::string value;
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&raw, &length, "TECFLIX_HTTP_MAX_THREADS") == 0 && raw != nullptr) {
        value = raw;
        std::free(raw);
    }
#else
    if (const char* raw = std::getenv("TECFLIX_HTTP_MAX_THREADS")) value = raw;
#endif
    std::size_t max_threads = kDefaultMaxThreads;
    if (!value.empty()) {
        char* end = nullptr;
        const long parsed = std::strtol(value.c_str(), &end, 10);
        if (end == value.c_str() || *end != '\0' || parsed < 1) {
            std::cerr << "TECFLIX_HTTP_MAX_THREADS inválido, se usa " << kDefaultMaxThreads
                      << '\n';
        } else {
            max_threads = static_cast<std::size_t>(parsed);
        }
    }
    return std::max(base_threads, max_threads);
}

// Instala un pool dinámico: la base de httplib (max(8, núcleos - 1)) queda siempre viva y
// se crean hilos extra a demanda hasta MaxThreadsFromEnv(); los extra terminan tras
// CPPHTTPLIB_THREAD_POOL_IDLE_TIMEOUT segundos sin trabajo. Llamar antes de listen().
inline void ConfigureThreadPool(httplib::Server& server) {
    const std::size_t base_threads = CPPHTTPLIB_THREAD_POOL_COUNT;
    const std::size_t max_threads = MaxThreadsFromEnv(base_threads);
    // httplib se queda con la cola que devolvemos y la libera él.
    server.new_task_queue = [base_threads, max_threads] {
        return new httplib::ThreadPool(base_threads, max_threads);
    };
}

}  // namespace tecflix::http
