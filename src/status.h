#ifndef MINIDB_STATUS_H
#define MINIDB_STATUS_H

/**
 * @file status.h
 * @brief 数据库操作状态码定义
 *
 * 采用STL风格的enum class定义错误码，
 * 提供统一的错误处理机制。
 */

namespace minidb {

/**
 * @brief 数据库操作状态码
 *
 * 使用STL风格的enum class，强类型枚举
 * 避免命名冲突，提供明确的语义
 */
enum class db_status : long {
    kSuccess         = 0,  ///< 操作成功
    kNotFound        = 1,  ///< 键不存在
    kKeyExists       = 2,  ///< 键已存在（插入重复键）
    kIOError         = 3,  ///< 文件IO错误
    kCorrupted       = 4,  ///< 数据文件损坏
    kFull            = 5,  ///< 存储空间已满
    kInvalidArgument = 6,  ///< 无效参数
    kNotOpen         = 7,  ///< 数据库未打开
    kBusy            = 8,  ///< 数据库正忙
    kClosed          = 9   ///< 数据库已关闭
};

/**
 * @brief 检查状态是否表示成功
 * @param s 状态码
 * @return 如果状态为kSuccess返回true
 */
[[nodiscard]] inline bool is_ok(db_status s) noexcept {
    return s == db_status::kSuccess;
}

/**
 * @brief 将状态码转换为可读字符串
 * @param s 状态码
 * @return 描述状态的字符串
 */
[[nodiscard]] inline const char* to_string(db_status s) noexcept {
    switch (s) {
        case db_status::kSuccess:         return "Success";
        case db_status::kNotFound:        return "Key not found";
        case db_status::kKeyExists:       return "Key already exists";
        case db_status::kIOError:         return "I/O error";
        case db_status::kCorrupted:       return "Data corrupted";
        case db_status::kFull:            return "Storage full";
        case db_status::kInvalidArgument: return "Invalid argument";
        case db_status::kNotOpen:         return "Database not open";
        case db_status::kBusy:            return "Database busy";
        case db_status::kClosed:          return "Database already closed";
        default:                          return "Unknown status";
    }
}

} // namespace minidb

#endif // MINIDB_STATUS_H