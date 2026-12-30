# VTK渲染系统

main 在 QApplication 前选择 QVTKOpenGLNativeWidget 默认格式。View 持有 vtkGenericOpenGLRenderWindow、vtkRenderer 和 TrackballCamera。geometry 将共享的 double 点转换成相对原点的 vtkPoints，顶点单元顺序与预览数组相同。数据源 ID 索引几何，图层 ID 索引各视图中的演员。

```mermaid
flowchart LR
 D[世界坐标] --> O[扣除工程原点]
 O --> P[vtkPolyData]
 P --> A[视口 A mapper]
 P --> B[视口 B mapper]
 A --> C[actor 与属性]
 B --> E[actor 与属性]
 C --> R[Render]
 E --> R
```

updateLayer 按列名设置 mapper，RGB 直接取色，Z、I 和 Class 经查找表。隐藏视口延后刷新，GPU 缓存可能随上下文增加。方向立方体和 XYZ 是根据相机矩阵绘制的指示器。标尺只在平行投影中显示，逻辑像素分辨率为 2 × ParallelScale / 视口高度。调试黑屏先核对 qwindows 和 OpenGL 模块来源，再看几何范围和相机裁剪面。
