/**
 * @file main.cpp
 * @brief miniDB 键值对数据库使用示例
 *
 * 展示miniDB的STL风格API使用方法，
 * 包括：打开/关闭、CRUD操作、迭代器遍历、
 * 批量操作、异常恢复等特性。
 */

#include "kv_store.h"
#include "status.h"
#include "option.h"

#include <iostream>
#include <string>
#include <cassert>
#include <vector>

// 使用miniDB命名空间
using namespace minidb;

/**
 * @brief 打印分隔线
 */
void print_separator(const char* title) {
    std::cout << "\n" << std::string(50, '=') << "\n";
    std::cout << "  " << title << "\n";
    std::cout << std::string(50, '=') << "\n" << std::endl;
}

/**
 * @brief 示例1：基本CRUD操作
 *
 * 展示数据库的打开、写入、读取、删除等基本功能。
 * 类似使用std::map的基本操作。
 */
void example_basic_crud() {
    print_separator("示例1：基本CRUD操作");

    // 创建默认配置，打开数据库
    // 类似 std::vector<int> vec; 的默认构造
    auto db = kv_store<>::open("test_basic.db");
    if (!db) {
        std::cerr << "打开数据库失败！" << std::endl;
        return;
    }

    // 写入键值对 - 类似 map["key"] = "value"
    std::cout << "1. 写入键值对：" << std::endl;
    db->put("name", "Alice");
    db->put("age", "25");
    db->put("city", "Beijing");
    db->put("job", "Engineer");
    std::cout << "   已写入4条记录" << std::endl;

    // 读取数据 - 类似 map.find()
    std::cout << "\n2. 读取数据：" << std::endl;
    std::string value;
    if (is_ok(db->get("name", value))) {
        std::cout << "   name = " << value << std::endl;
    }

    // 使用get_or（带默认值版本）
    std::cout << "\n3. 使用get_or（带默认值）：" << std::endl;
    std::cout << "   gender = " << db->get_or("gender", "unknown") << std::endl;

    // 检查键是否存在
    std::cout << "\n4. 检查键是否存在：" << std::endl;
    std::cout << "   contains 'name': " << (db->contains("name") ? "yes" : "no") << std::endl;
    std::cout << "   contains 'gender': " << (db->contains("gender") ? "yes" : "no") << std::endl;

    // 删除数据
    std::cout << "\n5. 删除键值对：" << std::endl;
    db_status s = db->erase("job");
    std::cout << "   删除 'job': " << (is_ok(s) ? "成功" : "失败") << std::endl;
    std::cout << "   当前记录数: " << db->size() << std::endl;

    // 清空数据库
    std::cout << "\n6. 清空数据库：" << std::endl;
    db->clear();
    std::cout << "   清空后记录数: " << db->size() << std::endl;

    // 数据库会在离开作用域时自动关闭（RAII）
    std::cout << "\n数据库将在析构时自动关闭（RAII）" << std::endl;
}

/**
 * @brief 示例2：迭代器遍历
 *
 * 展示STL风格的迭代器使用方式。
 * 支持范围 for 循环、正向/反向遍历、
 * 常量迭代器等标准STL迭代器特性。
 */
void example_iterator() {
    print_separator("示例2：迭代器遍历");

    auto db = kv_store<>::open("test_iter.db",
        option::default_options());

    // 插入一些测试数据
    db->put("alpha", "1");
    db->put("beta", "2");
    db->put("gamma", "3");
    db->put("delta", "4");
    db->put("epsilon", "5");

    // 使用范围 for 循环遍历（C++11起支持）
    // 类似 std::map 的范围 for 语法
    std::cout << "1. 范围for循环遍历（按key排序）：" << std::endl;
    for (const auto& [key, value] : *db) {
        std::cout << "   " << key << " => " << value << std::endl;
    }

    // 使用显式迭代器遍历
    std::cout << "\n2. 显式迭代器遍历：" << std::endl;
    for (auto it = db->cbegin(); it != db->cend(); ++it) {
        std::cout << "   " << it->first << " => " << it->second << std::endl;
    }

    // 反向遍历
    std::cout << "\n3. 反向遍历：" << std::endl;
    for (auto it = db->rbegin(); it != db->rend(); ++it) {
        std::cout << "   " << it->first << " => " << it->second << std::endl;
    }

    // 检查数据库大小
    std::cout << "\n4. 数据库统计：" << std::endl;
    std::cout << "   总记录数: " << db->size() << std::endl;
    std::cout << "   是否为空: " << (db->empty() ? "是" : "否") << std::endl;
}

/**
 * @brief 示例3：批量操作
 *
 * 展示批量写入和读取的用法，
 * 适合需要一次性处理大量数据的场景。
 */
void example_batch_operations() {
    print_separator("示例3：批量操作");

    auto db = kv_store<>::open("test_batch.db");

    // 批量写入
    std::cout << "1. 批量写入5条记录：" << std::endl;
    std::vector<std::pair<std::string, std::string>> batch_data = {
        {"key1", "value1"},
        {"key2", "value2"},
        {"key3", "value3"},
        {"key4", "value4"},
        {"key5", "value5"}
    };
    db->put_batch(batch_data);
    std::cout << "   写入完成，当前记录数: " << db->size() << std::endl;

    // 批量读取
    std::cout << "\n2. 批量读取指定键：" << std::endl;
    std::vector<std::string> keys_to_get = {"key1", "key3", "key5", "key_not_exist"};
    auto results = db->get_batch(keys_to_get);
    std::cout << "   成功获取 " << results.size() << " 条记录" << std::endl;
    for (const auto& [k, v] : results) {
        std::cout << "   " << k << " => " << v << std::endl;
    }
}

/**
 * @brief 示例4：持久化验证
 *
 * 验证数据是否真正持久化到磁盘。
 * 关闭数据库后重新打开，检查数据是否还在。
 */
void example_persistence() {
    print_separator("示例4：持久化验证");

    // 第一次运行：写入数据（禁用WAL以隔离问题）
    {
        std::cout << "1. 第一次运行：写入数据" << std::endl;
        option opt;
        opt.enable_wal = false;
        auto db = kv_store<>::open("test_persist.db", opt);
        if (!db) {
            std::cerr << "打开数据库失败！" << std::endl;
            return;
        }
        db->put("persistent_key", "persistent_value");
        db->put("number", "42");
        std::cout << "   已写入2条记录" << std::endl;
        // 显式flush确保持久化
        db->flush();
        std::cout << "   数据已刷入磁盘" << std::endl;
        // db在此作用域结束时自动close
    }

    // 第二次运行：读取数据
    {
        std::cout << "\n2. 第二次运行：读取数据（验证持久化）" << std::endl;
        auto db = kv_store<>::open("test_persist.db");
        std::cout << "   当前记录数: " << db->size() << std::endl;

        std::string value;
        if (is_ok(db->get("persistent_key", value))) {
            std::cout << "   persistent_key = " << value << std::endl;
        }
        if (is_ok(db->get("number", value))) {
            std::cout << "   number = " << value << std::endl;
        }
    }
}

/**
 * @brief 示例5：配置选项使用
 *
 * 展示如何自定义数据库配置，
 * 类似于STL容器的自定义分配器或比较器。
 */
void example_options() {
    print_separator("示例5：配置选项");

    // 自定义配置
    option custom_opt;
    custom_opt.cache_size = 512;           // 限制缓存大小
    custom_opt.max_value_size = 1024 * 10; // 限制值最大10KB
    custom_opt.auto_sync = true;           // 启用自动同步
    custom_opt.compression = compression_type::kNone;

    auto db = kv_store<>::open("test_config.db", custom_opt);
    if (!db) {
        std::cerr << "打开数据库失败" << std::endl;
        return;
    }

    std::cout << "数据库配置：" << std::endl;
    std::cout << "   缓存大小: " << db->options().cache_size << std::endl;
    std::cout << "   自动同步: " << (db->options().auto_sync ? "启用" : "禁用") << std::endl;
    std::cout << "   最大值大小: " << db->options().max_value_size << " 字节" << std::endl;

    db->put("config_test", "测试自定义配置的数据库");
    std::string val;
    if (is_ok(db->get("config_test", val))) {
        std::cout << "\n读取到的值: " << val << std::endl;
    }
}

/**
 * @brief 示例6：错误处理
 *
 * 展示如何检查和处理各种错误情况。
 */
void example_error_handling() {
    print_separator("示例6：错误处理");

    // 尝试打开不存在的文件（不设置create标志）
    option opt;
    opt.open_mode_flag = open_mode::kReadOnly;  // 只读模式
    // 此时打开失败应返回nullptr
    auto db = kv_store<>::open("nonexistent.db", opt);
    if (!db) {
        std::cout << "1. 打开不存在文件（只读模式）：预期失败 ✓" << std::endl;
    }

    // 创建一个数据库测试错误情况
    db = kv_store<>::open("test_errors.db");
    if (db) {
        // 获取不存在的键
        std::string val;
        db_status s = db->get("nonexistent_key", val);
        if (s == db_status::kNotFound) {
            std::cout << "2. 获取不存在的键：返回kNotFound ✓" << std::endl;
        }

        // 删除不存在的键
        s = db->erase("nonexistent_key");
        if (s == db_status::kNotFound) {
            std::cout << "3. 删除不存在的键：返回kNotFound ✓" << std::endl;
        }

        // 使用状态码字符串
        std::cout << "4. 状态码说明：" << std::endl;
        std::cout << "   kNotFound = " << to_string(db_status::kNotFound) << std::endl;
        std::cout << "   kSuccess  = " << to_string(db_status::kSuccess) << std::endl;
        std::cout << "   kIOError  = " << to_string(db_status::kIOError) << std::endl;
    }
}

/**
 * @brief 主函数
 *
 * 依次运行所有示例。
 */
int main() {
    std::cout << "\n";
    std::cout << "╔══════════════════════════════════════════════╗\n";
    std::cout << "║         miniDB 键值对数据库 使用示例         ║\n";
    std::cout << "║         STL风格接口 + 持久化存储             ║\n";
    std::cout << "╚══════════════════════════════════════════════╝\n";

    // 运行所有示例
    example_basic_crud();
    example_iterator();
    example_batch_operations();
    example_persistence();
    example_options();
    example_error_handling();

    // 清理测试文件
    std::cout << "\n" << std::string(50, '=') << "\n";
    std::cout << "  清理测试文件..." << std::endl;
    std::remove("test_basic.db");
    std::remove("test_iter.db");
    std::remove("test_batch.db");
    std::remove("test_persist.db");
    std::remove("test_config.db");
    std::remove("test_errors.db");
    std::cout << "  清理完成" << std::endl;

    std::cout << "\n所有示例运行完毕！" << std::endl;
    return 0;
}