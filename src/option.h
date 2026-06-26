#ifndef MINIDB_OPTION_H
#define MINIDB_OPTION_H

/**
 * @file option.h
 * @brief 数据库配置选项
 *
 * 借鉴STL中各种traits和policy的设计理念，
 * 提供可配置的数据库行为选项。
 */

#include <cstddef>
#include <chrono>

namespace minidb {

/**
 * @brief 数据库打开模式
 *
 * 类似STL中ios::openmode的位标志风格
 */
enum class open_mode : unsigned {
    kReadOnly  = 1 << 0,    ///< 只读模式
    kCreate    = 1 << 1,    ///< 不存在时创建
    kTruncate  = 1 << 2,    ///< 截断已有文件重新创建
    kNoLock    = 1 << 3     ///< 不加锁（单进程使用）
};

/// 读写模式（无任何标志位）
inline constexpr open_mode kReadWrite = static_cast<open_mode>(0);

/// 位运算支持
inline constexpr open_mode operator|(open_mode a, open_mode b) noexcept {
    return static_cast<open_mode>(
        static_cast<unsigned>(a) | static_cast<unsigned>(b)
    );
}

inline constexpr bool has_flag(open_mode value, open_mode flag) noexcept {
    return (static_cast<unsigned>(value) & static_cast<unsigned>(flag)) != 0;
}

/**
 * @brief 数据压缩选项
 */
enum class compression_type : unsigned char {
    kNone   = 0,  ///< 不压缩
    kSnappy = 1,  ///< Snappy压缩（快速）
    kZlib   = 2   ///< Zlib压缩（高压缩率）
};

/**
 * @brief 缓存策略
 */
enum class cache_policy : unsigned char {
    kLRU    = 0,  ///< 最近最少使用
    kFIFO   = 1,  ///< 先进先出
    kNone   = 2   ///< 无缓存
};

/**
 * @brief 数据库配置选项结构体
 *
 * 采用STL中policy-based design思想，
 * 通过选项结构体配置数据库行为。
 * 所有成员都有默认值，类似STL容器的默认构造行为。
 */
struct option {
    /// 打开模式，默认读写+创建
    open_mode open_mode_flag{kReadWrite | open_mode::kCreate};

    /// 内存中缓存条目数上限，0表示不限制
    size_t cache_size{1024};

    /// 缓存策略，默认LRU
    cache_policy cache{cache_policy::kLRU};

    /// 数据压缩方式，默认不压缩
    compression_type compression{compression_type::kNone};

    /// 是否启用WAL（Write-Ahead Log）日志
    bool enable_wal{true};

    /// 是否启用自动sync（每次写入后调用fsync）
    bool auto_sync{false};

    /// 单个键的最大长度（字节），0表示不限制
    size_t max_key_size{1024};

    /// 单个值的最大长度（字节），0表示不限制
    size_t max_value_size{1024 * 1024};  // 默认1MB

    /// 数据文件最大大小（字节），0表示不限制
    size_t max_file_size{0};

    /// WAL日志文件最大大小（字节）
    size_t wal_file_size{4 * 1024 * 1024};  // 默认4MB

    /// 合并操作的间隔（毫秒），0表示关闭自动合并
    std::chrono::milliseconds compaction_interval{60000};  // 默认1分钟

    /// 创建默认选项
    static option default_options() noexcept {
        return option{};
    }
};

} // namespace minidb

#endif // MINIDB_OPTION_H