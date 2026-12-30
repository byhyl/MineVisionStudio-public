# Python算法接口规范

仅工具菜单显式执行固定 demo_algorithm。Console::demo 校验描述文件的 id、版本、入口、运行时，创建独立 runs/UUID 目录。QProcess 传递参数数组，使用 -I -B -X utf8，写入一行 JSON 后关闭写端。输入例为 `{"sample_size":1000,"input":""}`。空文件名使用 0 至 n−1，指定文件则取前 n 字节。

```mermaid
sequenceDiagram
 participant U as 窗口
 participant C as Console
 participant P as Python
 U->>C: 参数和解释器
 C->>P: stdin JSON
 P-->>C: log / progress
 P-->>C: result 或 error
 C->>C: 校验退出状态和结果文件
 C-->>U: 状态和消息
```

progress.value 是 0 到 100，log.message 为中文文本。result.path 仅接受 result.json，限制 64 KiB 并拒绝符号链接。失败发送 error.message，返回非零退出码，stderr 另行读取。任务上限 30 秒。大对象使用路径和另行约定的二进制类型。read.py 是固定数据适配器，单独使用 300 秒超时。
