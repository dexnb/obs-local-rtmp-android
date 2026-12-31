/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Local RTMP Server - a Qt UI plugin for OBS for Android.
 *
 * The embedded RTMP server is rtmp-cpp (MIT, Copyright (c) 2025 Exil
 * Productions), vendored under third_party/rtmp-cpp. It listens on the
 * Android device, accepts an OBS publish stream, and relays it to VLC or
 * other RTMP players on localhost / the local network.
 */

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <obs-android-plugin-abi.h>

#include <QAbstractSocket>
#include <QCheckBox>
#include <QClipboard>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkInterface>
#include <QPointer>
#include <QPushButton>
#include <QFrame>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <memory>
#include <string>

#include "rtmp_server.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("local-rtmp", "en-US")

namespace {

constexpr const char *kDockId = "local-rtmp-dock";
constexpr const char *kAppName = "live";
constexpr const char *kStreamKey = "stream";
constexpr int kDefaultPort = 1935;

int toObsLogLevel(rtmp::LogLevel level)
{
	switch (level) {
	case rtmp::LogLevel::ERROR:
		return LOG_ERROR;
	case rtmp::LogLevel::WARN:
		return LOG_WARNING;
	case rtmp::LogLevel::DEBUG:
		return LOG_DEBUG;
	case rtmp::LogLevel::INFO:
	default:
		return LOG_INFO;
	}
}

bool rtmpLogBridge(const std::string &message, const rtmp::LogLevel &level)
{
	blog(toObsLogLevel(level), "[local-rtmp] %s", message.c_str());
	return true;
}

QString rtmpUrl(const QString &host, int port)
{
	return QStringLiteral("rtmp://%1:%2/%3/%4")
		.arg(host)
		.arg(port)
		.arg(QString::fromLatin1(kAppName))
		.arg(QString::fromLatin1(kStreamKey));
}

QString findLanIPv4()
{
	QString fallback;
	const auto interfaces = QNetworkInterface::allInterfaces();
	for (const QNetworkInterface &iface : interfaces) {
		const auto flags = iface.flags();
		if (!(flags & QNetworkInterface::IsUp) ||
		    !(flags & QNetworkInterface::IsRunning) ||
		    (flags & QNetworkInterface::IsLoopBack))
			continue;

		const QString ifaceName = iface.name().toLower();
		if (ifaceName.startsWith(QStringLiteral("rmnet")) ||
		    ifaceName.startsWith(QStringLiteral("ccmni")) ||
		    ifaceName.startsWith(QStringLiteral("pdp")) ||
		    ifaceName.startsWith(QStringLiteral("tun")) ||
		    ifaceName.startsWith(QStringLiteral("ppp")) ||
		    ifaceName.startsWith(QStringLiteral("dummy")) ||
		    ifaceName.startsWith(QStringLiteral("sit")) ||
		    ifaceName.startsWith(QStringLiteral("ip6tnl")))
			continue;
		const bool preferred = ifaceName.contains(QStringLiteral("wlan")) ||
				       ifaceName.contains(QStringLiteral("wifi")) ||
				       ifaceName.contains(QStringLiteral("eth")) ||
				       ifaceName.startsWith(QStringLiteral("en")) ||
				       ifaceName.startsWith(QStringLiteral("wl")) ||
				       ifaceName.startsWith(QStringLiteral("ap"));

		for (const QNetworkAddressEntry &entry : iface.addressEntries()) {
			const QHostAddress address = entry.ip();
			if (address.protocol() != QAbstractSocket::IPv4Protocol ||
			    address.isLoopback() || address.isLinkLocal())
				continue;

			const QString ip = address.toString();
			if (preferred)
				return ip;
			if (fallback.isEmpty())
				fallback = ip;
		}
	}
	return fallback;
}

} // namespace

class LocalRtmpDock : public QWidget {
public:
	explicit LocalRtmpDock(QWidget *parent = nullptr);
	~LocalRtmpDock() override;

	void autoStartIfNeeded();
	void shutdown();

private:
	void buildUi();
	QLineEdit *addUrlRow(QVBoxLayout *layout, const QString &label);
	void startServer();
	void stopServer();
	void applyTransportAndRestart();
	void refreshDynamicState();
	void refreshStatus();
	void updateUrls();
	void updateTransportLabels();
	void saveSettings();
	void copyText(const QString &text, const QString &what);

	std::unique_ptr<rtmp::RTMPServer> server_;
	bool running_ = false;
	bool localOnly_ = false;
	bool autoStart_ = true;
	int port_ = kDefaultPort;
	QString lastLanIp_;
	QString errorText_;

	QSpinBox *portSpin_ = nullptr;
	QCheckBox *localOnlyCheck_ = nullptr;
	QCheckBox *autoStartCheck_ = nullptr;
	QLabel *statusLabel_ = nullptr;
	QLabel *copyFeedbackLabel_ = nullptr;
	QPushButton *startStopButton_ = nullptr;
	QLineEdit *obsServerEdit_ = nullptr;
	QLineEdit *obsKeyEdit_ = nullptr;
	QLineEdit *fullUrlEdit_ = nullptr;
	QLineEdit *vlcLanEdit_ = nullptr;
	QTimer *refreshTimer_ = nullptr;
};

LocalRtmpDock::LocalRtmpDock(QWidget *parent) : QWidget(parent)
{
	{
		QSettings settings(QSettings::IniFormat, QSettings::UserScope,
				   QStringLiteral("dexnb"),
				   QStringLiteral("obs-local-rtmp"));
		port_ = std::clamp(settings.value(QStringLiteral("port"), kDefaultPort).toInt(),
				   1024, 65535);
		localOnly_ = settings.value(QStringLiteral("local_only"), false).toBool();
		autoStart_ = settings.value(QStringLiteral("auto_start"), true).toBool();
	}

	buildUi();
	updateUrls();
	refreshStatus();

	refreshTimer_ = new QTimer(this);
	connect(refreshTimer_, &QTimer::timeout, this,
		[this]() { refreshDynamicState(); });
	refreshTimer_->start(1000);
}

LocalRtmpDock::~LocalRtmpDock()
{
	shutdown();
}

void LocalRtmpDock::buildUi()
{
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);

	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget(scroll);
	scroll->setWidget(content);
	outer->addWidget(scroll);

	auto *root = new QVBoxLayout(content);
	root->setContentsMargins(12, 10, 12, 10);
	root->setSpacing(7);

	auto *heading = new QLabel(QStringLiteral("本地 RTMP 服务"), this);
	QFont headingFont = heading->font();
	headingFont.setBold(true);
	headingFont.setPointSize(std::max(headingFont.pointSize(), 11));
	heading->setFont(headingFont);
	root->addWidget(heading);

	statusLabel_ = new QLabel(this);
	root->addWidget(statusLabel_);

	auto *portRow = new QHBoxLayout();
	portRow->setSpacing(6);
	portRow->addWidget(new QLabel(QStringLiteral("监听端口"), this));
	portSpin_ = new QSpinBox(this);
	portSpin_->setRange(1024, 65535);
	portSpin_->setValue(port_);
	portSpin_->setToolTip(QStringLiteral("修改后点击「应用端口」重启服务"));
	portRow->addWidget(portSpin_, 1);
	auto *applyPortButton = new QPushButton(QStringLiteral("应用端口"), this);
	portRow->addWidget(applyPortButton);
	root->addLayout(portRow);

	localOnlyCheck_ = new QCheckBox(QStringLiteral("仅本机监听（127.0.0.1）"), this);
	localOnlyCheck_->setChecked(localOnly_);
	localOnlyCheck_->setToolTip(
		QStringLiteral("取消勾选后，局域网内的 VLC / 手机 / 电脑也可以拉流观看"));
	root->addWidget(localOnlyCheck_);

	autoStartCheck_ = new QCheckBox(QStringLiteral("打开 OBS 时自动启动 RTMP 服务"), this);
	autoStartCheck_->setChecked(autoStart_);
	root->addWidget(autoStartCheck_);

	startStopButton_ = new QPushButton(QStringLiteral("启动服务"), this);
	root->addWidget(startStopButton_);

	auto *separator = new QLabel(QStringLiteral("OBS 推流设置"), this);
	separator->setContentsMargins(0, 6, 0, 0);
	QFont sectionFont = separator->font();
	sectionFont.setBold(true);
	separator->setFont(sectionFont);
	root->addWidget(separator);

	obsServerEdit_ = addUrlRow(root, QStringLiteral("服务器地址"));
	obsKeyEdit_ = addUrlRow(root, QStringLiteral("串流密钥"));
	fullUrlEdit_ = addUrlRow(root, QStringLiteral("完整 RTMP 链接（本机）"));

	auto *copyFullButton = new QPushButton(QStringLiteral("一键复制 RTMP 链接"), this);
	root->addWidget(copyFullButton);

	auto *vlcLabel = new QLabel(QStringLiteral("VLC / 其他设备观看"), this);
	vlcLabel->setContentsMargins(0, 6, 0, 0);
	vlcLabel->setFont(sectionFont);
	root->addWidget(vlcLabel);

	vlcLanEdit_ = addUrlRow(root, QStringLiteral("局域网观看地址"));

	copyFeedbackLabel_ = new QLabel(this);
	copyFeedbackLabel_->setWordWrap(true);
	root->addWidget(copyFeedbackLabel_);

	auto *note = new QLabel(
		QStringLiteral("提示：OBS 的「服务器」填服务器地址、「串流密钥」填 stream。"
			       "RTMP 没有鉴权/加密，请只在可信局域网使用。"),
		this);
	note->setWordWrap(true);
	note->setStyleSheet(QStringLiteral("color: palette(mid);"));
	root->addWidget(note);
	root->addStretch(1);

	connect(applyPortButton, &QPushButton::clicked, this,
		[this]() { applyTransportAndRestart(); });
	connect(localOnlyCheck_, &QCheckBox::toggled, this,
		[this](bool checked) {
			localOnly_ = checked;
			saveSettings();
			applyTransportAndRestart();
		});
	connect(autoStartCheck_, &QCheckBox::toggled, this,
		[this](bool checked) {
			autoStart_ = checked;
			saveSettings();
		});
	connect(startStopButton_, &QPushButton::clicked, this, [this]() {
		port_ = portSpin_->value();
		localOnly_ = localOnlyCheck_->isChecked();
		saveSettings();
		if (running_)
			stopServer();
		else
			startServer();
	});
	connect(copyFullButton, &QPushButton::clicked, this, [this]() {
		copyText(fullUrlEdit_->text(), QStringLiteral("完整 RTMP 链接"));
	});
}

QLineEdit *LocalRtmpDock::addUrlRow(QVBoxLayout *layout, const QString &label)
{
	auto *labelWidget = new QLabel(label, this);
	auto *row = new QHBoxLayout();
	row->setSpacing(6);
	auto *edit = new QLineEdit(this);
	edit->setReadOnly(true);
	auto *copyButton = new QPushButton(QStringLiteral("复制"), this);
	copyButton->setFixedWidth(58);
	row->addWidget(edit, 1);
	row->addWidget(copyButton);
	layout->addWidget(labelWidget);
	layout->addLayout(row);
	connect(copyButton, &QPushButton::clicked, this,
		[this, edit, label]() { copyText(edit->text(), label); });
	return edit;
}

void LocalRtmpDock::updateTransportLabels()
{
	if (obsServerEdit_)
		obsServerEdit_->setText(QStringLiteral("rtmp://127.0.0.1:%1/%2")
						.arg(port_)
						.arg(QString::fromLatin1(kAppName)));
	if (obsKeyEdit_)
		obsKeyEdit_->setText(QString::fromLatin1(kStreamKey));
	if (fullUrlEdit_)
		fullUrlEdit_->setText(rtmpUrl(QStringLiteral("127.0.0.1"), port_));

	QString lanUrl;
	if (localOnly_) {
		lanUrl = QStringLiteral("仅本机监听，未开放局域网");
	} else {
		if (lastLanIp_.isEmpty())
			lastLanIp_ = findLanIPv4();
		lanUrl = lastLanIp_.isEmpty()
				 ? QStringLiteral("未检测到局域网 IPv4 地址")
				 : rtmpUrl(lastLanIp_, port_);
	}
	if (vlcLanEdit_)
		vlcLanEdit_->setText(lanUrl);
}

void LocalRtmpDock::updateUrls()
{
	updateTransportLabels();
}

void LocalRtmpDock::saveSettings()
{
	QSettings settings(QSettings::IniFormat, QSettings::UserScope,
			   QStringLiteral("dexnb"),
			   QStringLiteral("obs-local-rtmp"));
	settings.setValue(QStringLiteral("port"), port_);
	settings.setValue(QStringLiteral("local_only"), localOnly_);
	settings.setValue(QStringLiteral("auto_start"), autoStart_);
}

void LocalRtmpDock::startServer()
{
	stopServer();
	const QString bindAddress =
		localOnly_ ? QStringLiteral("127.0.0.1") : QStringLiteral("0.0.0.0");
	server_ = std::make_unique<rtmp::RTMPServer>(port_, bindAddress.toStdString());
	server_->enableRelay(true);
	server_->enableGOPCache(true);
	server_->setMaxPublishersPerStream(1);
	server_->setMaxPlayersPerStream(64);
	server_->setConnectionTimeout(120);

	bool started = false;
	const bool ok = server_->start(started);
	if (!ok || !started) {
		server_.reset();
		running_ = false;
		errorText_ = QStringLiteral("● 启动失败：端口 %1 可能被占用").arg(port_);
		statusLabel_->setStyleSheet(QStringLiteral("color: #ff6b6b;"));
		statusLabel_->setText(errorText_);
		startStopButton_->setText(QStringLiteral("启动服务"));
		return;
	}
	running_ = true;
	errorText_.clear();
	updateUrls();
	refreshStatus();
	startStopButton_->setText(QStringLiteral("停止服务"));
}

void LocalRtmpDock::stopServer()
{
	if (server_) {
		server_->stop();
		server_.reset();
	}
	running_ = false;
	errorText_.clear();
	if (statusLabel_) {
		statusLabel_->setStyleSheet(QStringLiteral("color: palette(mid);"));
		statusLabel_->setText(QStringLiteral("○ 已停止"));
	}
	if (startStopButton_)
		startStopButton_->setText(QStringLiteral("启动服务"));
}

void LocalRtmpDock::applyTransportAndRestart()
{
	port_ = std::clamp(portSpin_->value(), 1024, 65535);
	localOnly_ = localOnlyCheck_->isChecked();
	saveSettings();
	if (running_)
		startServer();
	else
		updateUrls();
}

void LocalRtmpDock::refreshStatus()
{
	if (!statusLabel_)
		return;
	if (!running_ || !server_) {
		if (!errorText_.isEmpty()) {
			statusLabel_->setStyleSheet(QStringLiteral("color: #ff6b6b;"));
			statusLabel_->setText(errorText_);
		} else {
			statusLabel_->setStyleSheet(QStringLiteral("color: palette(mid);"));
			statusLabel_->setText(QStringLiteral("○ 已停止"));
		}
		return;
	}

	const int publishers = server_->getActivePublishers();
	const int players = server_->getActivePlayers();
	statusLabel_->setStyleSheet(
		publishers > 0 ? QStringLiteral("color: #56d68b;")
			       : QStringLiteral("color: #f2c94c;"));
	statusLabel_->setText(QStringLiteral("● 运行中 · 推流端 %1 · 观看 %2")
				      .arg(publishers)
				      .arg(players));
}

void LocalRtmpDock::refreshDynamicState()
{
	const QString currentLanIp = findLanIPv4();
	if (currentLanIp != lastLanIp_) {
		lastLanIp_ = currentLanIp;
		updateUrls();
	}
	refreshStatus();
}

void LocalRtmpDock::copyText(const QString &text, const QString &what)
{
	if (text.isEmpty())
		return;
	QGuiApplication::clipboard()->setText(text);
	if (copyFeedbackLabel_) {
		copyFeedbackLabel_->setText(
			QStringLiteral("已复制：%1").arg(what));
		QTimer::singleShot(2500, this, [this]() {
			if (copyFeedbackLabel_)
				copyFeedbackLabel_->clear();
		});
	}
}

void LocalRtmpDock::autoStartIfNeeded()
{
	if (autoStart_ && !running_)
		startServer();
}

void LocalRtmpDock::shutdown()
{
	if (refreshTimer_)
		refreshTimer_->stop();
	stopServer();
}

static QPointer<LocalRtmpDock> g_dock;

bool obs_module_load()
{
	if (!obs_frontend_get_main_window())
		return false;

	rtmp::Logger::getInstance().setOnLog(rtmpLogBridge);
	rtmp::Logger::getInstance().setLevel(rtmp::LogLevel::INFO);

	auto *dock = new LocalRtmpDock();
	if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("Title"), dock)) {
		delete dock;
		return false;
	}
	g_dock = dock;
	QTimer::singleShot(0, dock, [dock]() { dock->autoStartIfNeeded(); });

	blog(LOG_INFO, "[local-rtmp] Loaded (ABI v%u)",
	     (unsigned)OBS_ANDROID_PLUGIN_ABI_VERSION);
	return true;
}

void obs_module_unload()
{
	if (!g_dock.isNull())
		g_dock->shutdown();
}

const char *obs_module_description(void)
{
	return obs_module_text("Description");
}
