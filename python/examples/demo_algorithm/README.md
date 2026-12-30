# 统计示例

stdin 接受一行 JSON，例如 {"sample_size":1000}。可选 input 为文件路径，读取开头至多 sample_size 字节。stdout 逐行输出 UTF-8 事件，在独立任务目录创建 result.json。退出码 2 表示输入或处理错误。详见 docs/08_Python算法接口规范.md。
