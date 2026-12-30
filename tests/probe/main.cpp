#include <QApplication>
#include <QTimer>
#include <QVTKOpenGLNativeWidget.h>
#include <vtkActor.h>
#include <vtkAutoInit.h>
#include <vtkCamera.h>
#include <vtkConeSource.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkPolyDataMapper.h>
#include <vtkRenderer.h>
VTK_MODULE_INIT(vtkRenderingOpenGL2)
VTK_MODULE_INIT(vtkInteractionStyle)
int main(int argc, char **argv) {
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication app(argc, argv);
    QVTKOpenGLNativeWidget w;
    vtkNew<vtkGenericOpenGLRenderWindow> win;
    vtkNew<vtkRenderer> r;
    vtkNew<vtkConeSource> cone;
    vtkNew<vtkPolyDataMapper> m;
    vtkNew<vtkActor> a;
    w.setRenderWindow(win);
    win->AddRenderer(r);
    m->SetInputConnection(cone->GetOutputPort());
    a->SetMapper(m);
    r->AddActor(a);
    r->ResetCamera();
    w.resize(480, 360);
    w.show();
    QTimer::singleShot(600, [&] {
        win->Render();
        auto before = w.grabFramebuffer();
        r->GetActiveCamera()->Azimuth(35);
        r->GetActiveCamera()->Zoom(1.3);
        win->Render();
        auto after = w.grabFramebuffer();
        bool ok = before != after && after.save("build/probe.png");
        w.close();
        app.exit(ok ? 0 : 2);
    });
    return app.exec();
}
