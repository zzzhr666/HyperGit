# HyperGit

HyperGit 是一个用 C++20 编写的 Git 风格版本控制系统学习项目。

项目以 Linus Torvalds 在 2005 年 4 月 8 日创建 Git 时的早期设计为学习线索：理解内容寻址对象库、index、tree、commit 和 ref 如何协作；再使用现代 C++ 与跨平台标准库重新实现这些核心思想。

HyperGit 不追求与 Git 仓库、对象格式或命令行完全兼容。它当前使用 SHA-256 和 Zstd，并尽量避免 POSIX 专属接口。

## 当前能力

- 初始化 `.hypergit` 仓库；
- SHA-256 内容寻址的 loose object 存储；
- Zstd 压缩对象；
- blob、tree、commit 对象的编码、解码、读写；
- 基于 `std::filesystem::path` 的跨平台 index；
- 将 index 转换为嵌套 tree；
- 基于 `HEAD` 符号引用和 branch ref 的线性提交；
- 原子更新 index、ref 和配置文件；
- `init`、`config --user`、`add`、`commit -m`、`log`、`status`、`restore` 和 `branch` 命令；
- `status` 可显示已暂存、未暂存和未跟踪的普通文件。
- `restore <path>...` 可将指定文件从 index 恢复到工作区；
- `restore --staged <path>...` 可将指定路径从 `HEAD` 恢复到 index。
- `branch <name>` 可从当前 `HEAD` 创建新的 branch ref。

当前尚未实现分支切换、远程仓库、合并和 Git
兼容。

## 环境要求

- 支持 C++20 的编译器；
- CMake 3.20 或更高版本；
- OpenSSL（SHA-256）；
- Zstd；
- GoogleTest（构建测试时需要）。

## 构建与测试

```bash
cmake -S . -B cmake-build-release -DCMAKE_BUILD_TYPE=Release
cmake --build cmake-build-release
ctest --test-dir cmake-build-release --output-on-failure
```

可执行文件为 `hyperGit`；在类 Unix 环境下通常位于：

```bash
./cmake-build-release/hyperGit
```

## 最小使用流程

初始化仓库：

```bash
hyperGit init
```

初始化会创建：

```text
.hypergit/
├── HEAD
└── objects/
```

其中 `HEAD` 初始内容为 `ref: refs/heads/main`；`main` 在首次提交前是 unborn branch。

提交前配置身份：

```bash
hyperGit config --user "Ada Lovelace" "ada@example.com"
```

暂存文件：

```bash
hyperGit add README.md src/main.cpp
```

查看当前工作区状态：

```bash
hyperGit status
```

创建提交：

```bash
hyperGit commit -m "Initial snapshot"
```

`commit` 会从当前 index 创建 tree，再创建 commit，最后将 `HEAD` 指向的 branch ref 更新为新 commit。首次提交没有 parent；后续提交将当前 branch 的 commit 作为唯一 parent。

当前 author 与 committer 都来自 `.hypergit/config` 中的 `[user]` 身份；时间使用 Unix 秒，时区暂时固定为 `+0000`。

从当前提交创建分支：

```bash
hyperGit branch feature
```

该命令创建 `refs/heads/feature` 并令其指向当前 `HEAD` commit；它不会切换
`HEAD`、index 或工作区。当前版本尚未支持 `switch`，因此后续 commit 仍会更新当前
分支。

查看线性提交历史：

```bash
hyperGit log
```

撤销工作区中尚未暂存的文件修改：

```bash
hyperGit restore README.md
```

该命令以 index 中的 blob 覆盖指定工作区文件，不修改 index 或 `HEAD`。

撤销指定文件的暂存修改：

```bash
hyperGit restore --staged README.md
```

该命令以 `HEAD` commit 中对应路径的内容更新 index，不修改工作区。若路径不在
`HEAD` 中、但存在于 index，则会从 index 删除该路径。

## 数据模型

```text
工作区文件
   │ add
   ▼
index ──► blob objects
   │ restore
   ├──────────────► 工作区文件
   │
   │ commit
   ▼
tree object ──► commit object ──► refs/heads/main
                                      ▲
                                      │
                                     HEAD
```

`restore --staged` 的数据流则是：

```text
HEAD commit ──► tree object ──► index
```

- `ObjectStore`：负责压缩、写入、读取和校验内容寻址对象；
- `Index`：负责暂存文件、维护有序 index；
- `Tree`：表示一个目录快照，目录可递归引用子 tree；
- `Commit`：记录根 tree、父提交、author、committer 和消息；
- `ReferenceStore`：读取 `HEAD`，并原子创建或更新 branch ref；
- `RepositoryConfig`：读写当前最小的 `[user]` 身份配置；
- `Repository`：聚合上述带状态的仓库组件。

## 与 Git 的主要差异

| 项目         | Git                      | HyperGit                                |
|--------------|--------------------------|-----------------------------------------|
| 目标         | 通用、成熟的版本控制系统 | 学习 Git 核心设计的 C++ 实践            |
| 哈希         | SHA-1 或 SHA-256         | SHA-256                                 |
| 对象压缩     | zlib                     | Zstd                                    |
| 平台抽象     | 包含大量平台相关实现     | 优先使用 C++ 标准库与 `std::filesystem` |
| index        | Git index 格式           | 自定义、带 SHA-256 校验的格式           |
| 仓库兼容     | 与 Git 工具链兼容        | 不兼容 Git 仓库                         |
| 当前提交模型 | 完整 DAG、分支和合并     | 可创建 branch ref；仅当前 HEAD branch 可提交，暂不支持切换或合并 |

## 设计原则

- 学习思想，而不是逐行复制早期 Git；
- 优先保持对象格式、索引和引用更新可验证；
- 先实现小而完整的路径，再逐步增加功能；
- 所有关键行为以自动化测试固定；
- 以跨平台为前提，避免将 POSIX 文件元数据作为核心模型。
