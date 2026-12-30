# VTK如何显示一份点云

在 src/view.cpp 的 geometry 里，SetPoint 写相对坐标，InsertNextCell 为点生成顶点单元。只写坐标而没有可绘制单元时，普通 PolyDataMapper 可能没有任何输出。RGB 数组有三个分量，Z 是单分量。

沿 Window::apply 到 View::updateLayer，注意每个 actor 使用自己的 mapper。试着把第二个视口切回 RGB，检查 project.data 的数量。显示差异无需重复解析源文件。
