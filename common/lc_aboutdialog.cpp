#include "lc_global.h"
#include "lc_qutils.h"
#include "lc_aboutdialog.h"
#include "ui_lc_aboutdialog.h"
#include "lc_application.h"
#include "lc_library.h"
#include "lc_mainwindow.h"
#include "lc_view.h"
#include "lc_glextensions.h"
#include "lc_viewwidget.h"
#include "lc_context.h"

lcAboutDialog::lcAboutDialog(QWidget* Parent)
	: QDialog(Parent), ui(new Ui::lcAboutDialog)
{
	ui->setupUi(this);
	lcSetupDialogHelp(this, ui->buttonBox);

#ifdef LC_CONTINUOUS_BUILD
	ui->version->setText(tr("LeoCAD Continuous Build %1").arg(QString::fromLatin1(QT_STRINGIFY(LC_CONTINUOUS_BUILD))));
#else
	ui->version->setText(tr("LeoCAD Version %1").arg(QString::fromLatin1(LC_VERSION_TEXT)));
#endif

	lcViewWidget* Widget = gMainWindow->GetActiveView()->GetWidget();
	lcScopedGLContextState ContextState;
	Widget->makeCurrent();

	QOpenGLContext* Context = Widget->context();
	QOpenGLFunctions* Functions = Context->functions();

	// QOpenGLWidget renders into a framebuffer whose format can differ from the window surface.
	GLint RedBits = 0, GreenBits = 0, BlueBits = 0, AlphaBits = 0, DepthBits = 0, StencilBits = 0;
	
	Functions->glGetIntegerv(GL_RED_BITS, &RedBits);
	Functions->glGetIntegerv(GL_GREEN_BITS, &GreenBits);
	Functions->glGetIntegerv(GL_BLUE_BITS, &BlueBits);
	Functions->glGetIntegerv(GL_ALPHA_BITS, &AlphaBits);
	Functions->glGetIntegerv(GL_DEPTH_BITS, &DepthBits);
	Functions->glGetIntegerv(GL_STENCIL_BITS, &StencilBits);
	
	const int ColorBits = RedBits + GreenBits + BlueBits + AlphaBits;

	const QString QtVersionFormat = tr("Qt Version %1 (compiled with %2)\n\n");
	const QString QtVersion = QtVersionFormat.arg(qVersion(), QT_VERSION_STR);

	const QString Connections = lcGetPiecesLibrary()->HasConnectionLibrary() ? tr("Connection Library: Installed\n\n") : tr("Connection Library: Not installed (shadow.bin), most pieces don't have all of their connections\n\n");

	const QString VersionFormat = tr("OpenGL Version %1 (GLSL %2)\n%3 - %4\n\n");
	const QString GLVersion(reinterpret_cast<const char*>(Functions->glGetString(GL_VERSION)));
	const QString ShaderVersion(reinterpret_cast<const char*>(Functions->glGetString(GL_SHADING_LANGUAGE_VERSION)));
	const QString Renderer(reinterpret_cast<const char*>(Functions->glGetString(GL_RENDERER)));
	const QString Vendor(reinterpret_cast<const char*>(Functions->glGetString(GL_VENDOR)));
	const QString Version = VersionFormat.arg(GLVersion, ShaderVersion, Renderer, Vendor);
	const QString BuffersFormat = tr("Color Buffer: %1 bits\nDepth Buffer: %2 bits\nStencil Buffer: %3 bits\n\n");
	const QString Buffers = BuffersFormat.arg(QString::number(ColorBits), QString::number(DepthBits), QString::number(StencilBits));

	const QString ExtensionsFormat = tr("Buffers: %1\nFramebuffers: %2\nBlendFuncSeparate: %3\nAnisotropic: %4\n");
	const QString VertexBuffers = gSupportsVertexBufferObject ? tr("Supported") : tr("Not supported");
	const QString Framebuffers = gSupportsFramebufferObject ? tr("Supported") : tr("Not supported");
	const QString BlendFuncSeparate = gSupportsBlendFuncSeparate ? tr("Supported") : tr("Not supported");
	const QString Anisotropic = gSupportsAnisotropic ? tr("Supported (max %1)").arg(gMaxAnisotropy) : tr("Not supported");

	const QString Extensions = ExtensionsFormat.arg(VertexBuffers, Framebuffers, BlendFuncSeparate, Anisotropic);

	ui->info->setText(QtVersion + Connections + Version + Buffers + Extensions);
}

lcAboutDialog::~lcAboutDialog()
{
	delete ui;
}
