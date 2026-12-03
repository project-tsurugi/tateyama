/*
 * Copyright 2018-2024 Project Tsurugi.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#pragma once

#include <set>
#include <mutex>
#include <condition_variable>
#include <string>
#include <queue>
#include <thread>
#include <sstream>
#include <string_view>
#include <functional>

#include <boost/version.hpp>

#include <glog/logging.h>
#include <tateyama/logging.h>

#include "tateyama/endpoint/ipc/wire.h"
#include "tateyama/endpoint/ipc/server_wires.h"

namespace tateyama::endpoint::ipc::bootstrap {

class server_wire_container_impl : public server_wire_container
{
    static constexpr std::size_t request_buffer_size = (1<<12);   //  4K bytes NOLINT
    static constexpr std::size_t response_buffer_size = (1<<13);  //  8K bytes NOLINT
    static constexpr std::size_t data_channel_overhead = 7700;   //  by experiment NOLINT
#if BOOST_VERSION < 108600
    static constexpr std::size_t total_overhead = (1<<14);   //  16K bytes by experiment NOLINT
#else
    static constexpr std::size_t total_overhead = ((1<<14) + (1<<16));   //  16K + 64K bytes to avoid new boost bug NOLINT
#endif

public:
    class resultset_wires_container_impl;

    // resultset_wire_container
    class resultset_wire_container_impl : public resultset_wire_container {
        class annex {
        public:
            explicit annex(std::size_t size);
            bool is_room(std::size_t length);
            // There is an assumption that write() and flush() are not executed simultaneously
            void write(char const* data, std::size_t length);
            void flush();
            void notify();
            bool transfer(tateyama::common::wire::shm_resultset_wire* wire, bool& released);
            bool exhausted();

        private:
            std::string buffer_{};
            std::string::const_iterator read_point_{};
            std::queue<std::size_t> chunks_{};
            std::size_t write_pos_{};
            std::size_t chunk_size_{};
            bool full_{};

            mutable std::mutex mtx_chunks_{};
            mutable std::condition_variable cnd_chunks_{};
        };

    public:
        resultset_wire_container_impl(tateyama::common::wire::shm_resultset_wire* resultset_wire, resultset_wires_container_impl& resultset_wires_container_impl, std::size_t datachannel_buffer_size);
        ~resultset_wire_container_impl() override;

        /**
         * @brief Copy and move constructers are delete.
         */
        resultset_wire_container_impl(resultset_wire_container_impl const&) = delete;
        resultset_wire_container_impl(resultset_wire_container_impl&&) = delete;
        resultset_wire_container_impl& operator = (resultset_wire_container_impl const&) = delete;
        resultset_wire_container_impl& operator = (resultset_wire_container_impl&&) = delete;

        void operator()();
        void write(char const* data, std::size_t length) override;
        void flush() override;
        void release(unq_p_resultset_wire_conteiner resultset_wire) override;
        [[nodiscard]] bool is_disposable() override;

    private:
        tateyama::common::wire::shm_resultset_wire* shm_resultset_wire_;
        resultset_wires_container_impl &envelope_;

        std::queue<std::unique_ptr<annex>> queue_{};
        std::thread writer_thread_{};
        bool annex_mode_{};
        std::atomic_bool thread_invoked_{};
        std::atomic_bool thread_active_{};
        bool released_{};

        mutable std::mutex mtx_queue_{};
        mutable std::condition_variable cnd_queue_{};

        std::size_t datachannel_buffer_size_;
        std::size_t current_record_size{};

        void write_complete();
    };
    static void resultset_wire_deleter_impl(resultset_wire_container* resultset_wire);

    // resultset_wires_container
    class resultset_wires_container_impl : public resultset_wires_container {
    public:
        //   for server
        resultset_wires_container_impl(boost::interprocess::managed_shared_memory* managed_shm_ptr, std::string_view name, std::size_t count, std::mutex& mtx_shm, std::size_t datachannel_buffer_size);
        //  constructor for client
        resultset_wires_container_impl(boost::interprocess::managed_shared_memory* managed_shm_ptr, std::string_view name, std::mutex& mtx_shm);
        ~resultset_wires_container_impl() override;

        /**
         * @brief Copy and move constructers are delete.
         */
        resultset_wires_container_impl(resultset_wires_container_impl const&) = delete;
        resultset_wires_container_impl(resultset_wires_container_impl&&) = delete;
        resultset_wires_container_impl& operator = (resultset_wires_container_impl const&) = delete;
        resultset_wires_container_impl& operator = (resultset_wires_container_impl&&) = delete;

        unq_p_resultset_wire_conteiner acquire() override;

        void set_eor() override;
        [[nodiscard]] bool is_closed() override;
        [[nodiscard]] bool is_disposable() override;
        // in case of the client timeout of keep alive and/or cancel request.
        // the buffer is not freed here, as writer threads may still be using it;
        // it is freed by the destructor, invoked by garbage_collector::dump() once the writers become disposable.
        // shm_resultset_wires_ must be kept valid here, as is_closed(), acquire() and notify_eor_conditional()
        // may still be called by other threads after force_close().
        void force_close() override;

        void add_released_writer(unq_p_resultset_wire_conteiner resultset_wire);
        void write_complete();

        // for client
        std::string_view get_chunk();
        void dispose(std::size_t);
        bool is_eor();

    private:
        boost::interprocess::managed_shared_memory* managed_shm_ptr_;
        std::string rsw_name_;
        tateyama::common::wire::shm_resultset_wires* shm_resultset_wires_{};
        bool server_;
        std::mutex& mtx_shm_;
        std::size_t datachannel_buffer_size_;

        std::set<unq_p_resultset_wire_conteiner> released_writers_{};
        std::atomic_ulong writers_{};
        std::atomic_ulong completed_writers_{};
        std::atomic_bool eor_{};
        std::atomic_flag notify_eor_{};
        bool forced_close_{};
        mutable std::mutex mtx_released_writers_{};
        
        friend class resultset_wire_container_impl;

        void notify_eor_conditional();

        //   for client
        std::string_view wrap_around_{};
        tateyama::common::wire::shm_resultset_wire* current_wire_{};

        tateyama::common::wire::shm_resultset_wire* active_wire();
    };
    static void resultset_deleter_impl(resultset_wires_container* resultset);

    class garbage_collector_impl : public garbage_collector
    {
    public:
        garbage_collector_impl() = default;
        ~garbage_collector_impl() override;

        /**
         * @brief Copy and move constructers are delete.
         */
        garbage_collector_impl(garbage_collector_impl const&) = delete;
        garbage_collector_impl(garbage_collector_impl&&) = delete;
        garbage_collector_impl& operator = (garbage_collector_impl const&) = delete;
        garbage_collector_impl& operator = (garbage_collector_impl&&) = delete;

        void put(unq_p_resultset_wires_conteiner wires) override;
        void dump() override;
        bool empty() override;
        // in case of the client timeout of keep alive.
        // the elements are not erased here (erasing them while iterating the set is undefined behavior);
        // they are destroyed together with this object when the session ends.
        void force_close() override;

    private:
        std::set<unq_p_resultset_wires_conteiner> resultset_wires_set_{};
        bool force_close_{};
        mutable std::mutex mtx_put_{};
        mutable std::mutex mtx_dump_{};
    };


    class wire_container_impl : public wire_container {
    public:
        wire_container_impl() = default;
        ~wire_container_impl() override = default;
        wire_container_impl(wire_container_impl const&) = delete;
        wire_container_impl(wire_container_impl&&) = delete;
        wire_container_impl& operator = (wire_container_impl const&) = delete;
        wire_container_impl& operator = (wire_container_impl&&) = delete;

        void initialize(tateyama::common::wire::unidirectional_message_wire* wire, char* bip_buffer);
        tateyama::common::wire::message_header peep();
        std::string_view payload() override;
        void read(char* to) override;
        std::size_t read_point() override;
        void dispose() override;
        void notify() override;

        // for mainly client, except for terminate request from server
        void write(const char* from, std::size_t len, tateyama::common::wire::message_header::index_type index);

    private:
        tateyama::common::wire::unidirectional_message_wire* wire_{};
        char* bip_buffer_{};
    };

    class response_wire_container_impl : public response_wire_container {
    public:
        response_wire_container_impl() = default;
        ~response_wire_container_impl() override = default;
        response_wire_container_impl(response_wire_container_impl const&) = delete;
        response_wire_container_impl(response_wire_container_impl&&) = delete;
        response_wire_container_impl& operator = (response_wire_container_impl const&) = delete;
        response_wire_container_impl& operator = (response_wire_container_impl&&) = delete;

        void initialize(tateyama::common::wire::unidirectional_response_wire* wire, char* bip_buffer);
        void write(const char* from, tateyama::common::wire::response_header header, bool blockable) override;
        void operator()();

        void notify_shutdown() override;
        void force_close();

        // for client
        tateyama::common::wire::response_header await();
        [[nodiscard]] tateyama::common::wire::response_header::length_type get_length() const;
        [[nodiscard]] tateyama::common::wire::response_header::index_type get_idx() const;
        [[nodiscard]] tateyama::common::wire::response_header::msg_type get_type() const;
        void read(char* to);
        void close();

    private:
        tateyama::common::wire::unidirectional_response_wire* wire_{};
        char* bip_buffer_{};
        mutable std::mutex write_mtx_{};
        mutable std::mutex thread_mtx_{};
        std::thread writer_thread_{};
        std::queue<std::pair<std::string, tateyama::common::wire::response_header>> responses_{};
        std::atomic_bool thread_active_{};
    };

    server_wire_container_impl(std::string_view name, std::string_view mutex_file, std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers, std::function<void(void)> clean_up);
    server_wire_container_impl(std::string_view name, std::string_view mutex_file, std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers);  // for tests

    /**
     * @brief Copy and move constructers are deleted.
     */
    server_wire_container_impl(server_wire_container_impl const&) = delete;
    server_wire_container_impl(server_wire_container_impl&&) = delete;
    server_wire_container_impl& operator = (server_wire_container_impl const&) = delete;
    server_wire_container_impl& operator = (server_wire_container_impl&&) = delete;

    ~server_wire_container_impl() override;

    wire_container* get_request_wire() override;
    response_wire_container& get_response_wire() override;

    unq_p_resultset_wires_conteiner create_resultset_wires(std::string_view name, std::size_t count) override;
    garbage_collector* get_garbage_collector() override;

    static std::size_t proportional_memory_size(std::size_t datachannel_buffer_size, std::size_t max_datachannel_buffers);

    /**
     * @brief notify worker thread of the client timeout of keep alive
     */
    void force_close() override;

    // for client
    std::unique_ptr<resultset_wires_container_impl> create_resultset_wires_for_client(std::string_view name);

private:
    std::string name_;
    std::unique_ptr<boost::interprocess::managed_shared_memory> managed_shared_memory_{};
    wire_container_impl request_wire_{};
    response_wire_container_impl response_wire_{};
    tateyama::common::wire::status_provider* status_provider_{};
    mutable std::mutex mtx_shm_{};
    std::unique_ptr<garbage_collector_impl> garbage_collector_impl_;

    std::size_t datachannel_buffer_size_;
    const std::function<void(void)> clean_up_;
};


class connection_container
{
public:
    explicit connection_container(std::string_view name, std::size_t threads, std::size_t admin_sessions);

    /**
     * @brief Copy and move constructers are deleted.
     */
    connection_container(connection_container const&) = delete;
    connection_container(connection_container&&) = delete;
    connection_container& operator = (connection_container const&) = delete;
    connection_container& operator = (connection_container&&) = delete;

    ~connection_container();
    tateyama::common::wire::connection_queue& get_connection_queue();

    // for diagnostic
    [[nodiscard]] std::size_t pending_requests() const;
    [[nodiscard]] std::size_t session_id_accepted() const;

    static std::size_t fixed_memory_size(std::size_t n);

private:
    std::string name_;
    std::unique_ptr<boost::interprocess::managed_shared_memory> managed_shared_memory_{};
    tateyama::common::wire::connection_queue* connection_queue_;

    static constexpr std::size_t initial_size = 720;      // obtained by experiment
    static constexpr std::size_t per_size = 112;          // obtained by experiment
};

};  // namespace tateyama::common::wire
