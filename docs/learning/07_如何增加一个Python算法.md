# 如何增加一个Python算法

先独立运行 tests/protocol.py。它在临时目录生成 10 字节文件，用前 7 字节验证和为 21。阅读 python/examples/demo_algorithm/main.py 里的 send，保持 stdout 每行一个事件，诊断输出写 stderr。

增加算法需要同时修改清单、参数输入、Console 的白名单与结果验证。示例把入口固定为 main.py，不能把项目文件中的字符串直接当程序执行。新增回归测试应覆盖无效参数、取消、超时、缺失输出和退出码。
