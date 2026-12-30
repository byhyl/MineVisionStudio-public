#pragma once
#include "model.h"
#include <QVTKOpenGLNativeWidget.h>
#include <QtWidgets>
#include <vtkActor.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkPolyData.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>
namespace minevision {
using Geometry = vtkSmartPointer<vtkPolyData>;
Geometry geometry(Source d, Vec origin);
class View : public QVTKOpenGLNativeWidget {
  public:
    vtkNew<vtkGenericOpenGLRenderWindow> win;
    vtkNew<vtkRenderer> renderer;
    QMap<QString, vtkSmartPointer<vtkActor>> actors, boxes;
    QWidget *hud;
    QRect legendRect;
    QPoint legendOffset;
    QString movingLegend;
    std::function<void(QString, QPoint)> legendMoved;
    void dragLegend(QPoint pos);
    QString selected, tool = "选择", unit, legend;
    bool axes = true, cube = true, grid = false;
    std::function<void()> activate, changed;
    std::function<void(QString, qint64)> picked;
    std::function<void(QPoint)> popup;
    int frames = 0;
    View();
    void updateLayer(const Layer &, const Style &, Source, Geometry);
    void remove(QString);
    void orient(int side = 6);
    void fit(QString id = {});
    void zoom(double factor);
    QJsonArray camera();
    void restore(QJsonArray, bool paint = true);
    std::function<void(QPainter &)> overlay;
    std::function<void(QPoint, bool, bool)> locate;
    void draw(QPainter &);
    void render();
    void pick(QPoint pos, bool center);
    QMap<QString, Source> detail;
    QMap<QString, Geometry> refined;
    QMap<QString, Work> requests;
    std::function<void(QRect)> region;
    QRubberBand *band = nullptr;
    QPoint press;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
};
class RasterView : public QGraphicsView {
  public:
    QGraphicsScene scene;
    QGraphicsPixmapItem *item;
    Source src;
    QString key;
    std::function<void(QString)> report;
    std::function<void()> activate, moved;
    void mousePressEvent(QMouseEvent *) override;
    std::function<void(QPainter &)> drawMarks;
    std::function<qint64(bool)> requestLock;
    std::function<void(QJsonObject)> sample;
    QJsonObject lockRequest;
    QPoint down;
    void mouseReleaseEvent(QMouseEvent *) override;
    void drawForeground(QPainter *, const QRectF &) override;
    bool adaptive = true;
    QProcess worker;
    QTemporaryDir temp;
    QTimer settle, hover;
    QMap<QString, QGraphicsPixmapItem *> visible;
    QCache<QString, QPixmap> lru{65536};
    QList<QJsonArray> todo;
    QPoint pixel{-1, -1};
    bool busy = false, wantPixel = false;
    int generation = 0, level = -1, hits = 0, requests = 0;
    void requestTiles();
    void sendNext();
    void consume();
    void changed();
    void oneToOne();
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    ~RasterView();
    RasterView(Source d, QString id);
    void fit();
    void resizeEvent(QResizeEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
};
} // namespace minevision
