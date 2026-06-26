#ifndef MINIDB_KV_STORE_H
#define MINIDB_KV_STORE_H

/**
 * @file kv_store.h
 * @brief 键值对数据库核心接口
 *
 * 采用STL风格设计的键值对数据库。
 * 提供类似std::map的迭代器接口，
 * 支持数据持久化、WAL日志、缓存等特性。
 *
 * 设计理念：
 * - 使用STL风格的命名规范（下划线命名、小写）
 * - 提供value_type、iterator、const_iterator等类型别名
 * - 支持范围for循环遍历
 * - RAII管理资源生命周期
 * - 异常安全保证
 */

#include "option.h"
#include "status.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <memory>
#include <map>
#include <set>
#include <utility>
#include <vector>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <filesystem>
#include <system_error>

namespace minidb {

/**
 * @brief 键值对数据库
 *
 * kv_store 是一个持久化的键值对存储引擎，
 * 使用有序map作为内存存储，文件作为持久化介质。
 *
 * @tparam Key    键类型（默认std::string）
 * @tparam Value  值类型（默认std::string）
 * @tparam Compare 键比较函数对象（默认std::less）
 *
 * 使用示例：
 * @code
 *   auto db = kv_store<>::open("test.db");
 *   db->put("name", "Alice");
 *   auto val = db->get("name");
 *   for (const auto& [k, v] : *db) {
 *       std::cout << k << ": " << v << "\n";
 *   }
 * @endcode
 */
template <
    typename Key = std::string,
    typename Value = std::string,
    typename Compare = std::less<Key>
>
class kv_store {
public:
    // =========================================================================
    // 类型定义（Type Definitions）
    // 类似STL容器的类型别名，方便泛型编程
    // =========================================================================

    using key_type        = Key;                    ///< 键类型
    using mapped_type     = Value;                  ///< 值类型
    using value_type      = std::pair<const Key, Value>;  ///< 键值对类型
    using size_type       = std::size_t;            ///< 大小类型
    using difference_type = std::ptrdiff_t;          ///< 差值类型
    using key_compare     = Compare;                ///< 键比较函数类型

    /// 存储引擎底层使用的map类型
    using storage_type    = std::map<Key, Value, Compare>;

    /// 分配器类型（复用map的分配器）
    using allocator_type  = typename storage_type::allocator_type;

private:
    // =========================================================================
    // 内部类型定义（Internal Type Definitions）
    // =========================================================================

    /// 存储映射（内存中的键值对）
    storage_type map_;

    /// 数据库配置选项
    option opts_;

    /// 数据库文件路径
    std::string db_path_;

    /// WAL日志文件路径
    std::string wal_path_;

    /// 互斥锁（读写分离）
    mutable std::shared_mutex mtx_;

    /// 数据库是否已打开
    bool is_open_{false};

    /// 数据库是否为只读模式
    bool is_readonly_{false};

    /// 启动序号（用于日志恢复时的序号生成）
    uint64_t sequence_{0};

    // =========================================================================
    // 文件格式常量（File Format Constants）
    // =========================================================================

    /// 魔数，用于标识miniDB数据文件
    static constexpr uint32_t kMagicNumber    = 0x4D444201;  // "MDB\1"

    /// 数据文件版本号
    static constexpr uint32_t kDataVersion    = 1;

    /// 日志文件魔数
    static constexpr uint32_t kLogMagicNumber = 0x4D444C01;  // "MDL\1"

    // =========================================================================
    // 记录类型（Record Type）
    // =========================================================================

    /// 日志记录类型
    enum class log_record_type : uint8_t {
        kPut   = 1,  ///< 写入操作
        kErase = 2   ///< 删除操作
    };

public:
    // =========================================================================
    // 迭代器定义（Iterator Definitions）
    //
    // 提供STL兼容的迭代器，支持：
    //   - 正向遍历 (begin/end)
    //   - 反向遍历 (rbegin/rend)
    //   - 常量遍历 (cbegin/cend)
    //   - 范围for循环
    // =========================================================================

    /**
     * @brief 正向迭代器（只读）
     *
     * 包装底层map的迭代器，提供只读访问键值对的能力。
     * 解引用返回 const value_type&。
     * 要修改数据请使用 put/erase 接口。
     */
    class const_iterator {
    public:
        /// STL迭代器标签（双向迭代器）
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type        = std::pair<const Key, Value>;
        using difference_type   = std::ptrdiff_t;
        using pointer           = const value_type*;
        using reference         = const value_type&;

        /// 默认构造函数
        const_iterator() = default;

        /// 从map迭代器构造
        explicit const_iterator(typename storage_type::const_iterator it) noexcept
            : it_(it) {}

        /// 解引用操作
        reference operator*()  const noexcept { return *it_; }
        pointer   operator->() const noexcept { return &(*it_); }

        /// 前置/后置递增
        const_iterator& operator++()    noexcept { ++it_; return *this; }
        const_iterator  operator++(int) noexcept {
            const_iterator tmp(*this); ++it_; return tmp;
        }

        /// 前置/后置递减
        const_iterator& operator--()    noexcept { --it_; return *this; }
        const_iterator  operator--(int) noexcept {
            const_iterator tmp(*this); --it_; return tmp;
        }

        /// 比较操作
        friend bool operator==(const const_iterator& a, const const_iterator& b) noexcept {
            return a.it_ == b.it_;
        }
        friend bool operator!=(const const_iterator& a, const const_iterator& b) noexcept {
            return a.it_ != b.it_;
        }

    private:
        typename storage_type::const_iterator it_;
        friend class kv_store;  // 允许kv_store访问私有成员
    };

    /**
     * @brief 反向迭代器（只读）
     */
    class const_reverse_iterator {
    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type        = std::pair<const Key, Value>;
        using difference_type   = std::ptrdiff_t;
        using pointer           = const value_type*;
        using reference         = const value_type&;

        const_reverse_iterator() = default;

        explicit const_reverse_iterator(
            typename storage_type::const_reverse_iterator it) noexcept
            : it_(it) {}

        reference operator*()  const noexcept { return *it_; }
        pointer   operator->() const noexcept { return &(*it_); }

        const_reverse_iterator& operator++()    noexcept { ++it_; return *this; }
        const_reverse_iterator  operator++(int) noexcept {
            const_reverse_iterator tmp(*this); ++it_; return tmp;
        }
        const_reverse_iterator& operator--()    noexcept { --it_; return *this; }
        const_reverse_iterator  operator--(int) noexcept {
            const_reverse_iterator tmp(*this); --it_; return tmp;
        }

        friend bool operator==(const const_reverse_iterator& a,
                               const const_reverse_iterator& b) noexcept {
            return a.it_ == b.it_;
        }
        friend bool operator!=(const const_reverse_iterator& a,
                               const const_reverse_iterator& b) noexcept {
            return a.it_ != b.it_;
        }

    private:
        typename storage_type::const_reverse_iterator it_;
        friend class kv_store;
    };

    // =========================================================================
    // 迭代器类型别名（Iterator Type Aliases）
    // =========================================================================

    using iterator               = const_iterator;           ///< 正向迭代器（只读）
    using reverse_iterator       = const_reverse_iterator;   ///< 反向迭代器（只读）

    // =========================================================================
    // 构造函数与析构函数（Constructor & Destructor）
    // =========================================================================

    /**
     * @brief 默认构造函数
     *
     * 创建一个未打开的数据库实例。
     * 必须调用 open() 后才能进行操作。
     */
    kv_store() = default;

    /**
     * @brief 析构函数
     *
     * 自动关闭数据库并刷新所有未写入的数据。
     * RAII惯用法：资源在析构时自动释放。
     */
    ~kv_store() {
        close();
    }

    // 禁止拷贝（拷贝一个数据库连接没有意义）
    kv_store(const kv_store&) = delete;
    kv_store& operator=(const kv_store&) = delete;

    // 允许移动语义
    kv_store(kv_store&& other) noexcept
        : map_(std::move(other.map_))
        , opts_(std::move(other.opts_))
        , db_path_(std::move(other.db_path_))
        , wal_path_(std::move(other.wal_path_))
        , is_open_(other.is_open_)
        , is_readonly_(other.is_readonly_)
        , sequence_(other.sequence_)
    {
        other.is_open_ = false;
    }

    kv_store& operator=(kv_store&& other) noexcept {
        if (this != &other) {
            close();
            map_        = std::move(other.map_);
            opts_       = std::move(other.opts_);
            db_path_    = std::move(other.db_path_);
            wal_path_   = std::move(other.wal_path_);
            is_open_    = other.is_open_;
            is_readonly_ = other.is_readonly_;
            sequence_   = other.sequence_;
            other.is_open_ = false;
        }
        return *this;
    }

    // =========================================================================
    // 静态工厂方法（Static Factory Methods）
    //
    // 类似 std::make_shared / std::make_unique 的工厂模式
    // =========================================================================

    /**
     * @brief 打开一个数据库
     *
     * @param path 数据库文件路径
     * @param opt  数据库配置选项
     * @return 成功时返回数据库的unique_ptr，失败时返回nullptr
     */
    static std::unique_ptr<kv_store> open(
        const std::string& path,
        const option& opt = option{}) noexcept
    {
        auto db = std::make_unique<kv_store>();
        db_status status = db->do_open(path, opt);
        if (is_ok(status)) {
            return db;
        }
        return nullptr;
    }

    // =========================================================================
    // 核心操作接口（Core Operations）
    // 类似 std::map 的 insert / find / erase 接口
    // =========================================================================

    /**
     * @brief 插入或更新一个键值对
     *
     * 类似于 std::map::insert_or_assign。
     *
     * @param k 键
     * @param v 值
     * @return db_status 操作状态
     */
    db_status put(const Key& k, const Value& v) {
        std::unique_lock lock(mtx_);

        if (!is_open_)  return db_status::kNotOpen;
        if (is_readonly_) return db_status::kInvalidArgument;

        // 参数校验
        if (opts_.max_key_size > 0 && k.size() > opts_.max_key_size) {
            return db_status::kInvalidArgument;
        }
        if (opts_.max_value_size > 0 && v.size() > opts_.max_value_size) {
            return db_status::kInvalidArgument;
        }

        // 先写入WAL日志
        if (opts_.enable_wal) {
            db_status s = append_wal(log_record_type::kPut, k, v);
            if (!is_ok(s)) return s;
        }

        // 写入内存
        map_[k] = v;

        return db_status::kSuccess;
    }

    /**
     * @brief 获取指定键的值（输出参数版本）
     *
     * @param k   要查找的键
     * @param val 输出参数，存储找到的值
     * @return db_status 操作状态
     */
    db_status get(const Key& k, Value& val) const {
        std::shared_lock lock(mtx_);

        if (!is_open_) return db_status::kNotOpen;

        auto it = map_.find(k);
        if (it == map_.end()) {
            return db_status::kNotFound;
        }

        val = it->second;
        return db_status::kSuccess;
    }

    /**
     * @brief 获取指定键的值（返回值版本，带默认值）
     *
     * @param k          要查找的键
     * @param default_val 键不存在时返回的默认值
     * @return Value 找到的值或默认值
     */
    Value get_or(const Key& k, const Value& default_val = Value{}) const {
        std::shared_lock lock(mtx_);

        if (!is_open_) return default_val;

        auto it = map_.find(k);
        if (it == map_.end()) {
            return default_val;
        }
        return it->second;
    }

    /**
     * @brief 删除指定键值对
     *
     * @param k 要删除的键
     * @return db_status 操作状态
     */
    db_status erase(const Key& k) {
        std::unique_lock lock(mtx_);

        if (!is_open_)  return db_status::kNotOpen;
        if (is_readonly_) return db_status::kInvalidArgument;

        auto it = map_.find(k);
        if (it == map_.end()) {
            return db_status::kNotFound;
        }

        // 先写入WAL日志
        if (opts_.enable_wal) {
            db_status s = append_wal(log_record_type::kErase, k, Value{});
            if (!is_ok(s)) return s;
        }

        map_.erase(it);
        return db_status::kSuccess;
    }

    /**
     * @brief 检查键是否存在
     *
     * 类似 std::map::contains（C++20）
     *
     * @param k 要检查的键
     * @return true 如果键存在
     */
    bool contains(const Key& k) const {
        std::shared_lock lock(mtx_);
        return is_open_ && map_.find(k) != map_.end();
    }

    /**
     * @brief 获取数据库中键值对的数量
     */
    size_type size() const noexcept {
        std::shared_lock lock(mtx_);
        return map_.size();
    }

    /**
     * @brief 检查数据库是否为空
     */
    bool empty() const noexcept {
        std::shared_lock lock(mtx_);
        return map_.empty();
    }

    /**
     * @brief 清空数据库
     */
    void clear() {
        std::unique_lock lock(mtx_);
        if (!is_open_) return;
        map_.clear();
    }

    /**
     * @brief 将内存中的数据刷入磁盘
     *
     * 类似 std::fstream::flush。
     * 确保所有写入操作持久化到磁盘。
     *
     * @return db_status 操作状态
     */
    db_status flush() {
        std::unique_lock lock(mtx_);

        if (!is_open_) return db_status::kNotOpen;
        if (is_readonly_) return db_status::kSuccess;  // 只读无需flush

        return write_all_to_file();
    }

    /**
     * @brief 关闭数据库
     *
     * 刷新所有数据后关闭。RAII析构函数会自动调用。
     */
    void close() noexcept {
        std::unique_lock lock(mtx_);

        if (!is_open_) return;

        // 刷新内存数据到文件
        if (!is_readonly_) {
            write_all_to_file();
        }

        is_open_ = false;
    }

    // =========================================================================
    // 迭代器接口（Iterator Interface）
    //
    // 提供STL标准的迭代器接口，支持范围for循环。
    // 示例：
    //   for (const auto& [key, value] : db) { ... }
    // =========================================================================

    /// 正向迭代器起始
    const_iterator begin() const noexcept {
        std::shared_lock lock(mtx_);
        return const_iterator(map_.begin());
    }

    /// 正向迭代器结束
    const_iterator end() const noexcept {
        std::shared_lock lock(mtx_);
        return const_iterator(map_.end());
    }

    /// 常量正向迭代器起始
    const_iterator cbegin() const noexcept { return begin(); }

    /// 常量正向迭代器结束
    const_iterator cend()   const noexcept { return end(); }

    /// 反向迭代器起始
    const_reverse_iterator rbegin() const noexcept {
        std::shared_lock lock(mtx_);
        return const_reverse_iterator(map_.rbegin());
    }

    /// 反向迭代器结束
    const_reverse_iterator rend() const noexcept {
        std::shared_lock lock(mtx_);
        return const_reverse_iterator(map_.rend());
    }

    // =========================================================================
    // 批量操作接口（Batch Operations）
    // =========================================================================

    /**
     * @brief 批量写入键值对
     *
     * @param pairs 要写入的键值对列表
     * @return db_status 操作状态
     */
    db_status put_batch(const std::vector<std::pair<Key, Value>>& pairs) {
        std::unique_lock lock(mtx_);

        if (!is_open_)  return db_status::kNotOpen;
        if (is_readonly_) return db_status::kInvalidArgument;

        for (const auto& [k, v] : pairs) {
            map_[k] = v;
            if (opts_.enable_wal) {
                db_status s = append_wal(log_record_type::kPut, k, v);
                if (!is_ok(s)) return s;
            }
        }

        return db_status::kSuccess;
    }

    /**
     * @brief 批量获取键值对
     *
     * @param keys 要获取的键列表
     * @return std::vector<std::pair<Key, Value>> 成功获取的键值对
     */
    std::vector<std::pair<Key, Value>> get_batch(
        const std::vector<Key>& keys) const
    {
        std::shared_lock lock(mtx_);
        std::vector<std::pair<Key, Value>> result;
        result.reserve(keys.size());

        for (const auto& k : keys) {
            auto it = map_.find(k);
            if (it != map_.end()) {
                result.emplace_back(it->first, it->second);
            }
        }
        return result;
    }

    // =========================================================================
    // 数据库元信息（Database Metadata）
    // =========================================================================

    bool is_open()   const noexcept { return is_open_; }
    bool is_readonly() const noexcept { return is_readonly_; }
    const std::string& path()    const noexcept { return db_path_; }
    const option& options() const noexcept { return opts_; }

private:
    // =========================================================================
    // 内部实现（Internal Implementation）
    // =========================================================================

    /**
     * @brief 内部打开数据库
     */
    db_status do_open(const std::string& path, const option& opt) noexcept {
        opts_        = opt;
        db_path_     = path;
        wal_path_    = path + ".wal";
        is_readonly_ = has_flag(opts_.open_mode_flag, open_mode::kReadOnly);

        // 检查文件是否存在
        bool file_exists = false;
        {
            std::ifstream f(path, std::ios::binary);
            file_exists = f.is_open();
        }

        // 如果设置了创建标志且文件不存在，创建空文件
        if (!file_exists && has_flag(opts_.open_mode_flag, open_mode::kCreate)) {
            std::ofstream f(path, std::ios::binary | std::ios::trunc);
            if (!f.is_open()) {
                return db_status::kIOError;
            }
            file_exists = true;
        }

        if (!file_exists) {
            return db_status::kIOError;
        }

        // 如果设置了截断标志，清空文件
        if (has_flag(opts_.open_mode_flag, open_mode::kTruncate)) {
            std::ofstream f(path, std::ios::binary | std::ios::trunc);
            if (!f.is_open()) {
                return db_status::kIOError;
            }
        }

        is_open_ = true;

        // 从数据文件加载已持久化的数据
        db_status s = load_from_file();
        if (!is_ok(s) && s != db_status::kNotFound) {
            is_open_ = false;
            return s;
        }

        // 从WAL日志恢复未完成的事务
        if (opts_.enable_wal) {
            s = recover_from_wal();
            if (!is_ok(s) && s != db_status::kNotFound) {
                is_open_ = false;
                return s;
            }
        }

        return db_status::kSuccess;
    }

    /**
     * @brief 从数据文件加载持久化数据
     *
     * 数据文件格式（二进制）：
     * [魔数(4字节)][版本号(4字节)]
     * [记录数(8字节)]
     * [记录1][记录2]...
     *
     * 每条记录格式：
     * [键长(2字节)][键数据...][值长(4字节)][值数据...]
     */
    db_status load_from_file() {
        std::ifstream file(db_path_, std::ios::binary);
        if (!file.is_open()) {
            return db_status::kIOError;
        }

        // 检查文件是否为空
        file.seekg(0, std::ios::end);
        std::streampos file_size = file.tellg();
        if (file_size == 0) {
            return db_status::kNotFound;
        }

        // 定位到文件开头
        file.seekg(0, std::ios::beg);

        // 读取并验证魔数
        uint32_t magic = 0;
        file.read(reinterpret_cast<char*>(&magic), sizeof(magic));
        if (file.fail() || magic != kMagicNumber) {
            return db_status::kCorrupted;
        }

        // 读取并验证版本号
        uint32_t version = 0;
        file.read(reinterpret_cast<char*>(&version), sizeof(version));
        if (file.fail() || version > kDataVersion) {
            return db_status::kCorrupted;
        }

        // 读取记录数
        uint64_t record_count = 0;
        file.read(reinterpret_cast<char*>(&record_count), sizeof(record_count));
        if (file.fail()) {
            return db_status::kCorrupted;
        }

        // 读取所有记录
        for (uint64_t i = 0; i < record_count; ++i) {
            Key   k{};
            Value v{};

            // 读取键长度和键数据
            uint16_t key_len = 0;
            file.read(reinterpret_cast<char*>(&key_len), sizeof(key_len));
            if (file.fail()) return db_status::kCorrupted;

            if (key_len > 0) {
                std::string key_buf(static_cast<size_t>(key_len), '\0');
                file.read(key_buf.data(), key_len);
                if (file.fail()) return db_status::kCorrupted;

                if constexpr (std::is_same_v<Key, std::string>) {
                    k = std::move(key_buf);
                } else {
                    k = Key(key_buf);
                }
            }

            // 读取值长度和值数据
            uint32_t val_len = 0;
            file.read(reinterpret_cast<char*>(&val_len), sizeof(val_len));
            if (file.fail()) return db_status::kCorrupted;

            if (val_len > 0) {
                std::string val_buf(static_cast<size_t>(val_len), '\0');
                file.read(val_buf.data(), val_len);
                if (file.fail()) return db_status::kCorrupted;

                if constexpr (std::is_same_v<Value, std::string>) {
                    v = std::move(val_buf);
                } else {
                    v = Value(val_buf);
                }
            }

            map_[k] = v;
            ++sequence_;
        }

        return db_status::kSuccess;
    }

    /**
     * @brief 将所有数据写入文件
     *
     * 将整个map序列化到磁盘文件。
     * 先写入临时文件再重命名，保证写入的原子性。
     */
    db_status write_all_to_file() {
        // 写入临时文件，避免写失败破坏原文件
        std::string tmp_path = db_path_ + ".tmp";
        std::ofstream file(tmp_path, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            return db_status::kIOError;
        }

        // 写入文件头
        uint32_t magic = kMagicNumber;
        file.write(reinterpret_cast<const char*>(&magic), sizeof(magic));

        uint32_t version = kDataVersion;
        file.write(reinterpret_cast<const char*>(&version), sizeof(version));

        uint64_t count = map_.size();
        file.write(reinterpret_cast<const char*>(&count), sizeof(count));

        // 写入所有键值对记录
        for (const auto& [k, v] : map_) {
            // 序列化键
            std::string k_str;
            if constexpr (std::is_same_v<Key, std::string>) {
                k_str = k;
            } else {
                // 对于非string类型，通过字符串流序列化
                k_str = std::to_string(k);
            }

            uint16_t key_len = static_cast<uint16_t>(k_str.size());
            file.write(reinterpret_cast<const char*>(&key_len), sizeof(key_len));
            file.write(k_str.data(), k_str.size());

            // 序列化值
            std::string v_str;
            if constexpr (std::is_same_v<Value, std::string>) {
                v_str = v;
            } else {
                v_str = std::to_string(v);
            }

            uint32_t val_len = static_cast<uint32_t>(v_str.size());
            file.write(reinterpret_cast<const char*>(&val_len), sizeof(val_len));
            file.write(v_str.data(), v_str.size());

            if (file.fail()) {
                return db_status::kIOError;
            }
        }

        file.flush();
        file.close();

        if (file.fail()) {
            std::remove(tmp_path.c_str());
            return db_status::kIOError;
        }

        // 原子替换：tmp -> db_file
        // 在Windows上，rename不会覆盖目标文件，需要先删除
        std::error_code ec;
        std::filesystem::remove(db_path_, ec);
        std::filesystem::rename(tmp_path, db_path_, ec);
        if (ec) {
            // rename失败，用流复制作为后备方案
            std::ifstream  src(tmp_path, std::ios::binary);
            std::ofstream  dst(db_path_, std::ios::binary | std::ios::trunc);
            if (!src.is_open() || !dst.is_open()) {
                std::error_code _;
                std::filesystem::remove(tmp_path, _);
                return db_status::kIOError;
            }
            dst << src.rdbuf();
            dst.flush();
            src.close();
            dst.close();
            std::error_code _;
            std::filesystem::remove(tmp_path, _);
        }

        return db_status::kSuccess;
    }

    /**
     * @brief 追加WAL日志记录
     *
     * WAL日志格式（二进制）：
     * [魔数(4字节)]
     * [序列号(8字节)][类型(1字节)][键长(2字节)][键...][值长(4字节)][值...]
     */
    db_status append_wal(log_record_type type, const Key& k, const Value& v) {
        std::ofstream wal(wal_path_, std::ios::binary | std::ios::app);
        if (!wal.is_open()) {
            // 创建新WAL文件
            wal.open(wal_path_, std::ios::binary | std::ios::trunc);
            if (!wal.is_open()) {
                return db_status::kIOError;
            }
            // 写入魔数
            uint32_t magic = kLogMagicNumber;
            wal.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
        }

        // 写入序列号
        uint64_t seq = ++sequence_;
        wal.write(reinterpret_cast<const char*>(&seq), sizeof(seq));

        // 写入记录类型
        uint8_t type_raw = static_cast<uint8_t>(type);
        wal.write(reinterpret_cast<const char*>(&type_raw), sizeof(type_raw));

        // 序列化并写入键
        std::string k_str;
        if constexpr (std::is_same_v<Key, std::string>) {
            k_str = k;
        } else {
            k_str = std::to_string(k);
        }
        uint16_t key_len = static_cast<uint16_t>(k_str.size());
        wal.write(reinterpret_cast<const char*>(&key_len), sizeof(key_len));
        wal.write(k_str.data(), k_str.size());

        // 序列化并写入值
        std::string v_str;
        if constexpr (std::is_same_v<Value, std::string>) {
            v_str = (type == log_record_type::kPut) ? v : Value{};
        } else {
            v_str = (type == log_record_type::kPut) ? std::to_string(v) : std::string{};
        }
        uint32_t val_len = static_cast<uint32_t>(v_str.size());
        wal.write(reinterpret_cast<const char*>(&val_len), sizeof(val_len));
        wal.write(v_str.data(), v_str.size());

        wal.flush();

        if (wal.fail()) {
            return db_status::kIOError;
        }

        return db_status::kSuccess;
    }

    /**
     * @brief 从WAL日志恢复数据
     *
     * 启动时检查WAL日志，重放所有未完成的写入操作。
     */
    db_status recover_from_wal() {
        std::ifstream wal(wal_path_, std::ios::binary);
        if (!wal.is_open()) {
            return db_status::kNotFound;
        }

        // 检查魔数
        uint32_t magic = 0;
        wal.read(reinterpret_cast<char*>(&magic), sizeof(magic));
        if (wal.fail() || magic != kLogMagicNumber) {
            wal.close();
            return db_status::kCorrupted;
        }

        // 重放所有日志记录
        while (true) {
            uint64_t seq = 0;
            wal.read(reinterpret_cast<char*>(&seq), sizeof(seq));
            if (wal.eof() || wal.fail()) break;

            uint8_t type_raw = 0;
            wal.read(reinterpret_cast<char*>(&type_raw), sizeof(type_raw));
            if (wal.fail()) break;

            log_record_type type = static_cast<log_record_type>(type_raw);

            // 读取键
            uint16_t key_len = 0;
            wal.read(reinterpret_cast<char*>(&key_len), sizeof(key_len));
            if (wal.fail()) break;

            Key k{};
            if (key_len > 0) {
                std::string key_buf(static_cast<size_t>(key_len), '\0');
                wal.read(key_buf.data(), key_len);
                if (wal.fail()) break;

                if constexpr (std::is_same_v<Key, std::string>) {
                    k = std::move(key_buf);
                } else {
                    k = Key(key_buf);
                }
            }

            // 读取值
            uint32_t val_len = 0;
            wal.read(reinterpret_cast<char*>(&val_len), sizeof(val_len));
            if (wal.fail()) break;

            if (type == log_record_type::kPut) {
                Value v{};
                if (val_len > 0) {
                    std::string val_buf(static_cast<size_t>(val_len), '\0');
                    wal.read(val_buf.data(), val_len);
                    if (wal.fail()) break;

                    if constexpr (std::is_same_v<Value, std::string>) {
                        v = std::move(val_buf);
                    } else {
                        v = Value(val_buf);
                    }
                }
                map_[k] = v;
            } else if (type == log_record_type::kErase) {
                map_.erase(k);
            }

            sequence_ = (std::max)(sequence_, seq);
        }

        wal.close();

        // 恢复完成后删除WAL文件
        std::error_code ec;
        std::filesystem::remove(wal_path_, ec);

        return db_status::kSuccess;
    }
};

} // namespace minidb

#endif // MINIDB_KV_STORE_H