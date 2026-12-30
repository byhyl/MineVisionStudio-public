#pragma once
#include "view.h"
#include <QtConcurrent>
namespace minevision {
QString root();
QString defaultPython();
QIcon icon(QString key);
class Console : public QTabWidget {
  public:
    QPlainTextEdit *output = new QPlainTextEdit, *python = new QPlainTextEdit;
    QTreeWidget *jobs = new QTreeWidget;
    QLabel *performance = new QLabel;
    QStringList lines;
    QLineEdit *search = new QLineEdit;
    QComboBox *level = new QComboBox;
    QMap<QTreeWidgetItem *, Work> running;
    QThreadPool pool;
    Console();
    ~Console();
    void log(QString text, QString module = "系统", QString severity = "INFO");
    void stop();
    void start(QString name, Work job, std::function<QString()> work, std::function<void(QString)> done);
    void demo(QString interpreter, int count, QString file = {}, QJsonObject context = {});
};
class CatalogTree : public QTreeWidget {
  public:
    std::function<void(QString, QStringList)> dropped;
    void dragMoveEvent(QDragMoveEvent *e) override { e->acceptProposedAction(); }
    void dragEnterEvent(QDragEnterEvent *e) override {
        if (e->source() == this || e->mimeData()->hasUrls())
            e->acceptProposedAction();
    }
    void dropEvent(QDropEvent *) override;
};
class Window : public QMainWindow {
  public:
    Project project;
    QSettings settings;
    Console *console = new Console;
    CatalogTree *tree = new CatalogTree;
    QTreeWidget *layers = new QTreeWidget;
    QScrollArea *properties = new QScrollArea;
    QTabWidget *tabs = new QTabWidget;
    QWidget *canvas = new QWidget;
    QGridLayout *grid = new QGridLayout(canvas);
    View *views[4];
    int active = 0, previous = -1;
    bool sync = false, dirty = false, testing = false;
    QString current;
    int epoch = 0, remaining = 0;
    QMap<QString, Geometry> meshes;
    QMap<QString, QAction *> actions;
    QMap<QString, QDockWidget *> docks;
    QByteArray initial;
    QLabel *status = new QLabel, *stats = new QLabel;
    QUndoStack undo;
    QTimer refresh;
    Window(bool test);
    ~Window();
    struct Pane {
        QWidget *panel = nullptr;
        QStackedWidget *stack = nullptr;
        QToolButton *title = nullptr, *link = nullptr, *symbol = nullptr;
        QComboBox *kind = nullptr;
        RasterView *r = nullptr;
        QString imageId;
        int group = 0, mode = 1;
        quint64 revision = 0;
        QJsonArray rasterCamera;
    } panes[4];
    QSplitter *rows = new QSplitter(Qt::Vertical), *line[2];
    std::array<int, 4> order{0, 1, 2, 3};
    bool distributing = false, queued = false;
    quint64 revision = 0;
    QSet<int> redraw;
    void initPanes();
    void showPanes();
    void updatePane(int);
    void activatePane(int);
    void checkpoint();
    void restorePanes();
    void attributes(qint64 vertex = -1);
    QJsonObject hoverPoint;
    QTimer pointTimer;
    int snapRadius = 7;
    bool querying = false, linkedPointer = true;
    quint64 pickToken = 0;
    Work precise;
    void attachQuery(RasterView *, int);
    void queryMode(bool);
    void pointAt(int, QPoint, bool, bool = false);
    void overlay(int, QPainter &);
    void savePoints(QString path = {});
    void exactPoint(int, QPoint, Source, QString, bool);
    void lockPoint(int, QString, const Point &, bool, QString);
    void removeMark();
    void redrawMarks();
    void relativeHeight();
    void spatialReference();
    void symbology();
    void browseDataset(Source);
    void menus();
    void theme(bool light);
    void resetLayout();
    void arrange(int mode);
    void workspace(QString name);
    void changedCamera();
    void updateTitle(bool modified = true);
    QMap<QString, Work> pending;
    QString filter;
    bool hideEmpty = false;
    QTimer lodTimer;
    QMap<QString, Work> indexing;
    void buildIndex(Source d, bool force = false);
    void refine(int i, QRect roi = {});
    void clearDetail(int i, QString id = {});
    void catalog();
    void drawCatalog();
    void eraseResource(QString key);
    void wizard(QStringList files = {}, QString parent = {}, QString type = {});
    void refreshTrees();
    void select(QString id);
    void inspect();
    void change(Layer layer);
    void apply();
    void addLayer(QString id);
    void removeLayers();
    void raster(QString key);
    void importFile(QString path, QString existing = {}, QString folder = {}, QString type = {},
                    QJsonObject options = {});
    bool confirm();
    bool save(bool copy = false);
    void open(QString file = {});
    void reset(Project p);
    void preferences();
    void python();
    void recent(QMenu *);
    void closeEvent(QCloseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    View *view() { return views[active]; }
    RasterView *image() {
        return tabs->currentIndex() == 0 ? panes[active].r
                                         : dynamic_cast<RasterView *>(tabs->currentWidget());
    }
    Layer *layer() { return project.find(current); }
};
qint64 memory(bool peak = false);
} // namespace minevision
