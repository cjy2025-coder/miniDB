# miniDB - 一个STL风格的键值对数据库

## 项目简介

miniDB 是一个轻量级、header-only的键值对存储数据库，采用 STL 风格的设计理念。整个数据库引擎仅由头文件组成，包含即用，无需编译链接。

### 设计理念

- **STL风格API**：命名规范、迭代器接口、类型别名、范围for支持，使用体验与 `std::map` 一致
- **Header-only**：包含 `kv_store.h` 即可使用全部功能，无需编译
- **RAII资源管理**：构造/析构自动管理数据库生命周期
- **异常安全**：所有操作返回状态码，提供强异常安全保证
- **泛型设计**：支持自定义键值类型和比较函数
- **线程安全**：读写锁分离，支持并发访问

## 核心特性

| 特性 | 说明 |
|------|------|
| **CRUD操作** | put / get / erase / contains / clear |
| **迭代器** | 正向/反向/常量迭代器，支持范围for |
| **持久化** | 二进制文件格式存储，启动时自动恢复 |
| **WAL日志** | 预写日志，保证数据一致性 |
| **批量操作** | put_batch / get_batch 批量处理 |
| **线程安全** | shared_mutex 读写锁分离 |
| **可配置** | 缓存大小、压缩、同步策略等选项 |
| **状态码** | 详细的错误码和描述字符串 |

## 快速开始

### 1. 包含头文件

```cpp
#include "kv_store.h"
using namespace minidb;
```

### 2. 基本使用

```cpp
// 打开数据库（不存在则自动创建）
auto db = kv_store<>::open("test.db");

// 写入键值对
db->put("name", "Alice");
db->put("age", "25");

// 读取数据
std::string value;
if (is_ok(db->get("name", value))) {
    std::cout << value;  // 输出: Alice
}

// 使用默认值版本
std::cout << db->get_or("gender", "unknown");  // 输出: unknown

// 删除
db->erase("age");

// 检查是否存在
if (db->contains("name")) { /* ... */ }

// 获取大小
size_t count = db->size();
```

### 3. 迭代器遍历

```cpp
// 范围for循环（按key排序）
for (const auto& [key, value] : *db) {
    std::cout << key << " => " << value << "\n";
}

// 反向遍历
for (auto it = db->rbegin(); it != db->rend(); ++it) {
    std::cout << it->first << " => " << it->second << "\n";
}
```

### 4. 持久化验证

```cpp
// 第一次运行
{
    auto db = kv_store<>::open("persist.db");
    db->put("key", "value");
    db->flush();  // 刷入磁盘
}  // 自动关闭

// 第二次运行 - 数据还在！
{
    auto db = kv_store<>::open("persist.db");
    std::cout << db->get_or("key", "not found");  // 输出: value
}
```

## 构建与运行

### 使用 CMake

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build .
./bin/minidb
```

### 直接编译

```bash
g++ -std=c++17 -I src src/main.cpp -o minidb
./minidb
```

## 项目结构

```
miniDB/
├── CMakeLists.txt          # CMake构建配置
├── README.md               # 项目说明
└── src/
    ├── kv_store.h          # 核心数据库引擎（header-only）
    ├── option.h            # 配置选项
    ├── status.h            # 状态码定义
    └── main.cpp            # 使用示例
```

## API 参考

### 类模板 `kv_store<Key, Value, Compare>`

| 接口 | 描述 |
|------|------|
| `static open(path, opt)` | 打开数据库（工厂方法） |
| `put(k, v)` | 插入/更新键值对 |
| `get(k, val)` | 获取值（输出参数） |
| `get_or(k, default)` | 获取值（带默认值） |
| `erase(k)` | 删除键值对 |
| `contains(k)` | 检查键是否存在 |
| `size()` | 获取记录数 |
| `empty()` | 是否为空 |
| `clear()` | 清空数据库 |
| `flush()` | 刷入磁盘 |
| `close()` | 关闭数据库 |
| `begin() / end()` | 正向迭代器 |
| `rbegin() / rend()` | 反向迭代器 |
| `put_batch(pairs)` | 批量写入 |
| `get_batch(keys)` | 批量读取 |

## 许可

MIT License