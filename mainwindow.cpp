#include "mainwindow.h"

#include <QComboBox>
#include <QCompleter>
#include <QColor>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QSplitter>
#include <QRegularExpression>
#include <QPushButton>
#include <QSerialPortInfo>
#include <QSpinBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QToolButton>
#include <QTabWidget>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QTextStream>
#include <QVBoxLayout>
#include <cmath>
#include <cstring>
#include <limits>
#include <xlsxdocument.h>

class HistogramWidget final : public QWidget {
public:
    explicit HistogramWidget(QWidget *parent = nullptr) : QWidget(parent) { setMinimumHeight(220); setCursor(Qt::OpenHandCursor); }
    void setBins(const QVector<quint16> &bins) { bins_ = bins; clampView(); update(); }
    int peakIndex() const { int index = -1; quint16 peak = 0; for (int i = 0; i < bins_.size(); ++i) if (index < 0 || bins_.at(i) > peak) { peak = bins_.at(i); index = i; } return index; }
    quint16 peakValue() const { const int index = peakIndex(); return index >= 0 ? bins_.at(index) : 0; }
    void resetZoom() { viewStart_ = 0; viewCount_ = 0; update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.fillRect(rect(), QColor("#FFFFFF"));
        p.setPen(QColor("#D8DEE8")); p.drawRect(rect().adjusted(0, 0, -1, -1));
        if (bins_.isEmpty()) { p.setPen(QColor("#7A8599")); p.drawText(rect(), Qt::AlignCenter, "等待直方图数据..."); return; }
        clampView(); const int start = viewStart_; const int count = viewCount_ ? viewCount_ : bins_.size();
        quint16 maximum = 1; for (int i = start; i < start + count; ++i) maximum = qMax(maximum, bins_.at(i));
        const QRect area = rect().adjusted(58, 18, -16, -42);
        p.setPen(QColor("#E8ECF2")); p.drawLine(area.bottomLeft(), area.bottomRight()); p.drawLine(area.topLeft(), area.bottomLeft());
        // 柱状图按屏幕像素聚合，避免 1024 根柱/折线在高帧率下造成重绘卡顿。
        const int bars = qMax(1, qMin(area.width(), count));
        p.setPen(Qt::NoPen); p.setBrush(QColor("#007AFF"));
        for (int bar = 0; bar < bars; ++bar) {
            const int begin = start + bar * count / bars;
            const int end = qMax(begin + 1, start + (bar + 1) * count / bars);
            quint16 value = 0; for (int i = begin; i < end; ++i) value = qMax(value, bins_.at(i));
            const int height = qRound(static_cast<double>(area.height()) * value / maximum);
            // 即使只查看 1 个 bin，也要将该 bin 铺满整个绘图区，不能挤在左侧 1 像素。
            const int x1 = area.left() + bar * area.width() / bars;
            const int x2 = area.left() + (bar + 1) * area.width() / bars;
            p.drawRect(x1, area.bottom() - height, qMax(1, x2 - x1 - 1), height);
        }
        p.setPen(QColor("#E8ECF2"));
        for (int tick = 1; tick < 5; ++tick) {
            const int y = area.bottom() - area.height() * tick / 4;
            p.drawLine(area.left(), y, area.right(), y);
        }
        p.setPen(QColor("#657184"));
        for (int tick = 0; tick <= 4; ++tick) {
            const quint16 yValue = qRound(static_cast<double>(maximum) * (4 - tick) / 4);
            const int y = area.bottom() - area.height() * tick / 4;
            p.drawText(4, y + 4, QString::number(yValue));
            const int xValue = start + qRound(static_cast<double>(count - 1) * tick / 4);
            const int x = area.left() + area.width() * tick / 4;
            p.drawText(x - 16, area.bottom() + 19, QString::number(xValue));
        }
        p.drawText(5, 13, "Y（计数）");
        p.drawText(area.right() - 64, height() - 7, "X（bin）");
        p.drawText(area.left() + 5, area.top() + 14, QString("缩放 ×%1").arg(static_cast<double>(bins_.size()) / count, 0, 'f', 2));
    }
    void wheelEvent(QWheelEvent *event) override {
        if (bins_.isEmpty()) return;
        const int oldCount = viewCount_ ? viewCount_ : bins_.size();
        const int wheelDelta = event->angleDelta().y() != 0 ? event->angleDelta().y() : event->pixelDelta().y();
        if (wheelDelta == 0) { event->ignore(); return; }
        // 使用 ceil/floor，保证在 1 bin 时也能正常向外缩放；兼容鼠标滚轮和触控板。
        const int newCount = qBound(1, wheelDelta > 0
            ? qMax(1, static_cast<int>(std::floor(oldCount * 0.80)))
            : static_cast<int>(std::ceil(oldCount * 1.25)), bins_.size());
        if (newCount == oldCount) { event->accept(); return; }
        const qreal ratio = qBound(0.0, (event->position().x() - 58) / qMax(1, width() - 74), 1.0);
        const int anchor = viewStart_ + qRound(ratio * qMax(0, oldCount - 1));
        viewCount_ = newCount;
        viewStart_ = qBound(0, anchor - qRound(ratio * qMax(0, newCount - 1)), bins_.size() - newCount);
        update(); event->accept();
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && !bins_.isEmpty()) { dragging_ = true; dragX_ = event->position().x(); setCursor(Qt::ClosedHandCursor); event->accept(); return; }
        QWidget::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (!dragging_) { QWidget::mouseMoveEvent(event); return; }
        const int count = viewCount_ ? viewCount_ : bins_.size();
        const qreal delta = event->position().x() - dragX_;
        const int binsDelta = qRound(delta * count / qMax(1, width() - 74));
        if (binsDelta) { viewStart_ = qBound(0, viewStart_ - binsDelta, bins_.size() - count); dragX_ = event->position().x(); update(); }
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && dragging_) { dragging_ = false; setCursor(Qt::OpenHandCursor); event->accept(); return; }
        QWidget::mouseReleaseEvent(event);
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override { resetZoom(); event->accept(); }
private:
    void clampView() { if (bins_.isEmpty()) { viewStart_ = 0; viewCount_ = 0; return; } if (!viewCount_) return; viewCount_ = qBound(1, viewCount_, bins_.size()); viewStart_ = qBound(0, viewStart_, bins_.size() - viewCount_); }
    QVector<quint16> bins_; int viewStart_ = 0; int viewCount_ = 0; bool dragging_ = false; qreal dragX_ = 0;
};

class LineChartWidget final : public QWidget {
public:
    explicit LineChartWidget(QWidget *parent = nullptr) : QWidget(parent) { setMinimumHeight(300); }
    void setSeries(const QVector<double> &values, const QString &name) { values_ = values; name_ = name; update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.fillRect(rect(), Qt::white);
        const QRect area = rect().adjusted(58, 18, -20, -42);
        p.setPen(QColor("#D8DEE8")); p.drawRect(area);
        if (values_.isEmpty()) { p.setPen(QColor("#7A8599")); p.drawText(area, Qt::AlignCenter, "开流后显示实时数据"); return; }
        double minimum = values_.front(), maximum = minimum;
        for (double value : values_) { minimum = qMin(minimum, value); maximum = qMax(maximum, value); }
        if (qFuzzyCompare(minimum + 1.0, maximum + 1.0)) { minimum -= 1.0; maximum += 1.0; }
        for (int i = 1; i < 5; ++i) { const int y = area.top() + area.height() * i / 5; p.setPen(QColor("#EEF1F5")); p.drawLine(area.left(), y, area.right(), y); }
        QPainterPath path;
        for (int i = 0; i < values_.size(); ++i) {
            const qreal x = area.left() + area.width() * i / qMax(1, values_.size() - 1);
            const qreal y = area.bottom() - area.height() * (values_.at(i) - minimum) / (maximum - minimum);
            if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
        }
        p.setRenderHint(QPainter::Antialiasing); p.setPen(QPen(QColor("#007AFF"), 1.7)); p.drawPath(path);
        p.setPen(QColor("#657184"));
        p.drawText(6, area.top() + 5, QString::number(maximum, 'g', 7));
        p.drawText(6, area.bottom(), QString::number(minimum, 'g', 7));
        p.drawText(area.left(), height() - 14, QString("时间（最近 %1 帧）").arg(values_.size()));
        p.drawText(area.right() - 150, height() - 14, name_);
    }
private:
    QVector<double> values_;
    QString name_;
};

class HeatmapWidget final : public QWidget {
public:
    explicit HeatmapWidget(QWidget *parent = nullptr) : QWidget(parent) { setMinimumSize(520, 480); }
    void setValues(const QVector<double> &values, int active) { values_ = values; active_ = active; update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.fillRect(rect(), Qt::white);
        const QRect area = rect().adjusted(60, 36, -18, -42); const int cellW = area.width() / 10, cellH = area.height() / 10;
        bool have = false; double lo = 0, hi = 0;
        for (double v : values_) if (std::isfinite(v)) { if (!have) lo = hi = v; else { lo = qMin(lo, v); hi = qMax(hi, v); } have = true; }
        if (!have) { p.setPen(QColor("#7A8599")); p.drawText(area, Qt::AlignCenter, "开始扫描后显示 10×10 热力图"); return; }
        if (qFuzzyCompare(lo + 1.0, hi + 1.0)) hi = lo + 1.0;
        for (int row = 0; row < 10; ++row) for (int col = 0; col < 10; ++col) {
            const int i = row * 10 + col; QRect box(area.left() + col * cellW, area.top() + row * cellH, cellW, cellH);
            const double v = i < values_.size() ? values_.at(i) : std::numeric_limits<double>::quiet_NaN();
            QColor color = QColor("#F2F2F7");
            if (std::isfinite(v)) { const double t = qBound(0.0, (v - lo) / (hi - lo), 1.0); color = QColor::fromRgbF(1.0 - t * .05, .98 - t * .35, .72 - t * .62); }
            p.fillRect(box.adjusted(1, 1, -1, -1), color); p.setPen(i == active_ ? QPen(QColor("#FF9500"), 3) : QPen(QColor("#FFFFFF"), 1)); p.drawRect(box.adjusted(1, 1, -1, -1));
            if (std::isfinite(v) && cellW >= 42) { p.setPen(color.lightnessF() < .55 ? Qt::white : QColor("#1D1D1F")); p.drawText(box, Qt::AlignCenter, QString::number(v, 'g', 5)); }
        }
        p.setPen(QColor("#657184")); for (int i = 0; i < 10; ++i) { p.drawText(area.left() + i * cellW, 22, QString::number(i)); p.drawText(24, area.top() + i * cellH + cellH / 2, QString::number(i)); }
        p.drawText(area.left(), height() - 13, QString("低：%1").arg(lo, 0, 'g', 6)); p.drawText(area.right() - 110, height() - 13, QString("高：%1").arg(hi, 0, 'g', 6));
    }
private: QVector<double> values_; int active_ = -1;
};

namespace {
constexpr quint8 kHead = 0xA5;
constexpr quint8 kDeviceId = 0x09;
constexpr quint8 kDeviceType = 0x20;
constexpr quint8 kChannel = 0x00;
constexpr quint8 kReadCmd = 0x04;
constexpr quint8 kWriteCmd = 0x03;
constexpr int kMaxHistAddress = 0x07FF; // 2 KiB, offset in bytes.
constexpr int kDefaultRamSize = 2048;
constexpr int kTimeoutMs = 1000;
constexpr int kSnTimeoutMs = 3000;

QString hex(quint32 value, int width) {
    return QString("0x%1").arg(value, width, 16, QLatin1Char('0')).toUpper();
}

QString bitNumbers(quint32 mask) {
    QStringList bits;
    for (int bit = 0; bit < 32; ++bit) {
        if (mask & (1u << bit)) bits.append(QString::number(bit));
    }
    return bits.join("、");
}

double streamMetricValue(const QByteArray &data, const QString &name) {
    auto u8 = [&data](int o) { return static_cast<quint8>(data.at(o)); };
    auto u16 = [&u8](int o) { return static_cast<double>(u8(o) | (static_cast<quint16>(u8(o + 1)) << 8)); };
    auto u32 = [&u8](int o) { return static_cast<double>(static_cast<quint32>(u8(o)) | (static_cast<quint32>(u8(o + 1)) << 8) | (static_cast<quint32>(u8(o + 2)) << 16) | (static_cast<quint32>(u8(o + 3)) << 24)); };
    auto f32 = [&data](int o) { float v = 0; std::memcpy(&v, data.constData() + o, sizeof(v)); return static_cast<double>(v); };
    if (name == "real_dis") return f32(0); if (name == "sa_avg") return u16(4); if (name == "sa_cut") return u16(6); if (name == "icc_peak_out") return u16(8); if (name == "icc_ready") return u8(10); if (name == "ts_id") return u8(11);
    const QRegularExpression item("^(ctd|va|csum|mdy|vld|map|real_scale)\\[(\\d)\\]$"); const auto m = item.match(name);
    if (m.hasMatch()) { const QString type = m.captured(1); const int i = m.captured(2).toInt(); if (type == "map") return u16(59 + i * 2); if (type == "real_scale") return u16(67 + i * 2); const int off = 12 + i * 13; if (type == "ctd") return u16(off); if (type == "va") return u16(off + 2); if (type == "csum") return u32(off + 4); if (type == "mdy") return u32(off + 8); return u8(off + 12); }
    if (name == "temperture_code") return u16(51); if (name == "SNR") return u16(53); if (name == "hist_sta_dec_cnt") return u32(55);
    if (name == "temp_cali_fix") return f32(75); if (name == "offset_cali_fix") return f32(79); if (name == "csum_cali_fix") return f32(83); if (name == "xtalk_ins") return u32(87); if (name == "osc_cnt") return u16(91);
    return std::numeric_limits<double>::quiet_NaN();
}
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setupUi();
    timeout_.setSingleShot(true);
    connect(&serial_, &QSerialPort::readyRead, this, &MainWindow::onReadyRead);
    connect(&timeout_, &QTimer::timeout, this, &MainWindow::onTimeout);
    connect(&serial_, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (error != QSerialPort::NoError)
            appendLog(QString("串口错误：%1").arg(serial_.errorString()));
    });
    refreshPorts();
}

void MainWindow::setupUi() {
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(12);
    central->setStyleSheet(R"(
        QWidget { background: #F5F5F7; color: #1D1D1F; font-family: "SF Pro Text", "Helvetica Neue", sans-serif; font-size: 13px; }
        QGroupBox { font-weight: 600; font-size: 14px; background: #FFFFFF; border: 1px solid #D2D2D7; border-radius: 10px; margin-top: 12px; padding: 15px 12px 11px; }
        QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 4px; color: #1D1D1F; }
        QLabel { background: transparent; color: #424245; }
        QLineEdit, QComboBox, QSpinBox { min-height: 28px; padding: 2px 8px; background: #FFFFFF; border: 1px solid #C7C7CC; border-radius: 6px; selection-background-color: #007AFF; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border: 2px solid #007AFF; }
        QLineEdit:read-only { background: #F2F2F7; color: #007AFF; font-weight: 600; }
        QPushButton { min-height: 29px; padding: 2px 13px; background: #FFFFFF; border: 1px solid #C7C7CC; border-radius: 6px; color: #007AFF; font-weight: 500; }
        QPushButton:hover { background: #F0F7FF; border-color: #007AFF; }
        QPushButton:disabled { color: #8E8E93; background: #F2F2F7; border-color: #E5E5EA; }
        QPushButton[primary="true"] { background: #007AFF; color: white; border-color: #007AFF; font-weight: 600; }
        QPushButton[primary="true"]:hover { background: #006FE6; }
        QTabWidget::pane { border: 0; background: transparent; }
        QTabBar::tab { min-width: 118px; padding: 8px 16px; color: #6E6E73; background: #E5E5EA; border: 0; border-radius: 7px; margin-right: 5px; }
        QTabBar::tab:selected { color: #FFFFFF; background: #007AFF; font-weight: 600; }
        QPlainTextEdit { background: #10131A; color: #D7E3F4; border: 1px solid #2D3440; border-radius: 8px; padding: 8px; font-family: "SF Mono", Menlo, monospace; font-size: 12px; }
        QTableWidget { background: #FFFFFF; alternate-background-color: #F7F9FC; border: 1px solid #DDE2EA; border-radius: 8px; gridline-color: #E5E5EA; }
        QHeaderView::section { background: #F2F4F8; color: #424245; padding: 7px; border: 0; border-bottom: 1px solid #DDE2EA; font-weight: 600; }
        QScrollBar:vertical { width: 10px; background: transparent; margin: 4px; }
        QScrollBar::handle:vertical { background: #C7C7CC; border-radius: 5px; min-height: 28px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar:horizontal { height: 10px; background: transparent; margin: 4px; }
        QScrollBar::handle:horizontal { background: #C7C7CC; border-radius: 5px; min-width: 28px; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
        QScrollArea { border: none; background: transparent; }
        QPushButton:hover { background: #F2F2F7; }
        QPushButton:pressed { background: #E5E5EA; }
        QPushButton[primary="true"] { background: #007AFF; border-color: #007AFF; color: white; }
        QPushButton[primary="true"]:hover { background: #0071E3; border-color: #0071E3; }
        QPushButton[primary="true"]:pressed { background: #0062C4; }
        QToolButton[spad="true"] { background:#F2F2F7; color:#C7C7CC; border:1px solid #D1D1D6; border-radius:5px; font-size:16px; }
        QToolButton[spad="true"]:checked { background:#007AFF; color:#FFFFFF; border-color:#007AFF; }
        QPushButton:disabled { color: #AEAEB2; border-color: #D1D1D6; background: #F2F2F7; }
        QTableWidget { background: #FFFFFF; alternate-background-color: #F9F9FB; border: 1px solid #D2D2D7; border-radius: 8px; gridline-color: #E5E5EA; selection-background-color: #D9ECFF; selection-color: #1D1D1F; }
        QHeaderView::section { background: #F2F2F7; color: #6E6E73; padding: 7px; border: none; border-bottom: 1px solid #D2D2D7; font-weight: 600; }
        QPlainTextEdit { background: #1C1C1E; color: #E5E5EA; border: none; border-radius: 8px; padding: 8px; font-family: "SF Mono", Menlo, monospace; font-size: 12px; }
        QStatusBar { background: #F5F5F7; color: #6E6E73; }
    )");

    auto *serialGroup = new QGroupBox("串口", central);
    auto *serialLayout = new QGridLayout(serialGroup);
    portBox_ = new QComboBox(serialGroup);
    baudBox_ = new QComboBox(serialGroup);
    baudBox_->addItems({"921600", "115200", "460800"});
    auto *refresh = new QPushButton("刷新", serialGroup);
    openButton_ = new QPushButton("打开串口", serialGroup);
    openButton_->setProperty("primary", true);
    serialLayout->addWidget(new QLabel("端口:"), 0, 0);
    serialLayout->addWidget(portBox_, 0, 1);
    serialLayout->addWidget(refresh, 0, 2);
    serialLayout->addWidget(new QLabel("波特率:"), 0, 3);
    serialLayout->addWidget(baudBox_, 0, 4);
    serialLayout->addWidget(openButton_, 0, 5);
    moduleTypeEdit_ = new QLineEdit("DTS6005", serialGroup);
    moduleTypeEdit_->setPlaceholderText("例如 DTS6005");
    serialLayout->addWidget(new QLabel("模组类型:"), 1, 0);
    serialLayout->addWidget(moduleTypeEdit_, 1, 1, 1, 2);
    versionLabel_ = new QLabel("版本：未读取", serialGroup);
    serialLayout->addWidget(versionLabel_, 2, 0, 1, 6);
    snLabel_ = new QLabel("SN：未读取", serialGroup);
    serialLayout->addWidget(snLabel_, 3, 0, 1, 6);
    topVersionLabel_ = new QLabel("顶板版本：未读取", serialGroup);
    serialLayout->addWidget(topVersionLabel_, 4, 0, 1, 6);
    layout->addWidget(serialGroup);
    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connect(openButton_, &QPushButton::clicked, this, &MainWindow::togglePort);

    auto *tabs = new QTabWidget(central);
    tabs->setUsesScrollButtons(true);
    tabs->setElideMode(Qt::ElideNone);
    auto *histTab = new QWidget(tabs);
    auto *histTabLayout = new QVBoxLayout(histTab);
    histTabLayout->setContentsMargins(0, 0, 0, 0);
    auto *histScroll = new QScrollArea(histTab);
    histScroll->setWidgetResizable(true);
    histScroll->setFrameShape(QFrame::NoFrame);
    auto *histContent = new QWidget(histScroll);
    auto *histLayout = new QVBoxLayout(histContent);
    histLayout->setContentsMargins(4, 4, 4, 4);
    histLayout->setSpacing(12);
    histScroll->setWidget(histContent);
    histTabLayout->addWidget(histScroll);

    auto *histogramTab = new QScrollArea(tabs);
    histogramTab->setWidgetResizable(true); histogramTab->setFrameShape(QFrame::NoFrame);
    auto *histogramContent = new QWidget(histogramTab); auto *histogramLayout = new QVBoxLayout(histogramContent);
    histogramLayout->setContentsMargins(8, 8, 8, 8); histogramTab->setWidget(histogramContent);
    auto *histogramControls = new QHBoxLayout;
    histogramStreamButton_ = new QPushButton("读取直方图", histogramContent); histogramStreamButton_->setProperty("primary", true);
    histogramResetZoomButton_ = new QPushButton("复位缩放", histogramContent);
    histogramStatus_ = new QLabel("未读取", histogramContent);
    histogramControls->addWidget(histogramStreamButton_);
    histogramControls->addWidget(histogramResetZoomButton_);
    histogramControls->addWidget(new QLabel("滚轮缩放，按住左键拖动，双击复位；每帧实时刷新", histogramContent));
    histogramControls->addStretch();
    histogramPeakLabel_ = new QLabel("最高峰：(x, y) = (-, -)", histogramContent);
    histogramControls->addWidget(histogramPeakLabel_);
    histogramControls->addWidget(histogramStatus_);
    histogramLayout->addLayout(histogramControls);
    histogramView_ = new HistogramWidget(histogramContent); histogramLayout->addWidget(histogramView_, 1);
    histogramLog_ = new QPlainTextEdit(histogramContent); histogramLog_->setReadOnly(true); histogramLog_->setMaximumBlockCount(2000); histogramLog_->setMinimumHeight(160); histogramLog_->setPlaceholderText("直方图 TX / RX / 解析日志"); histogramLayout->addWidget(histogramLog_);
    connect(histogramStreamButton_, &QPushButton::clicked, this, &MainWindow::toggleHistogramStream);
    connect(histogramResetZoomButton_, &QPushButton::clicked, histogramView_, &HistogramWidget::resetZoom);

    auto *staticTab = new QScrollArea(tabs);
    staticTab->setWidgetResizable(true); staticTab->setFrameShape(QFrame::NoFrame);
    auto *staticContent = new QWidget(staticTab);
    auto *staticLayout = new QVBoxLayout(staticContent); staticLayout->setContentsMargins(8, 8, 8, 8);
    staticTab->setWidget(staticContent);
    auto *staticControls = new QHBoxLayout;
    staticReadButton_ = new QPushButton("读取静态区（E6）", staticTab);
    staticWriteButton_ = new QPushButton("写入静态区（E4）", staticTab);
    staticStoreButton_ = new QPushButton("保存静态区（E5）", staticTab);
    staticWriteButton_->setProperty("primary", true);
    staticControls->addWidget(staticReadButton_); staticControls->addWidget(staticWriteButton_); staticControls->addWidget(staticStoreButton_); staticControls->addStretch();
    staticLayout->addLayout(staticControls);
    staticAreaEdit_ = new QPlainTextEdit(staticTab);
    staticAreaEdit_->setPlaceholderText("读取后显示 88 字节十六进制数据；写入时需输入 88 字节，前 6 字节保留，协议只写入第 6~85 字节。");
    staticLog_ = new QPlainTextEdit(staticTab); staticLog_->setReadOnly(true); staticLog_->setMaximumBlockCount(1000); staticLog_->setPlaceholderText("静态区 TX / RX 日志");
    auto *staticSplitter = new QSplitter(Qt::Vertical, staticTab);
    staticSplitter->addWidget(staticAreaEdit_);
    staticSplitter->addWidget(staticLog_);
    staticSplitter->setStretchFactor(0, 2);
    staticSplitter->setStretchFactor(1, 1);
    staticSplitter->setSizes({360, 220});
    staticLayout->addWidget(staticSplitter, 1);
    connect(staticReadButton_, &QPushButton::clicked, this, &MainWindow::readStaticArea);
    connect(staticWriteButton_, &QPushButton::clicked, this, &MainWindow::writeStaticArea);
    connect(staticStoreButton_, &QPushButton::clicked, this, &MainWindow::storeStaticArea);

    auto *spadTab = new QScrollArea(tabs);
    spadTab->setWidgetResizable(true); spadTab->setFrameShape(QFrame::NoFrame);
    auto *spadContent = new QWidget(spadTab);
    auto *spadLayout = new QVBoxLayout(spadContent); spadLayout->setContentsMargins(8, 8, 8, 8);
    spadTab->setWidget(spadContent);
    auto *spadControls = new QHBoxLayout;
    spadReadButton_ = new QPushButton("读取全部 SPAD", spadTab);
    spadClearButton_ = new QPushButton("清除当前图样", spadTab);
    spadWriteButton_ = new QPushButton("确认并下发全部配置", spadTab); spadWriteButton_->setProperty("primary", true);
    auto *spadHint = new QLabel("单击蓝色圆点开/关 SPAD；每行对应间接地址，左侧 bit9 → 右侧 bit0", spadTab);
    spadControls->addWidget(spadHint); spadControls->addStretch(); spadControls->addWidget(spadReadButton_); spadControls->addWidget(spadClearButton_); spadControls->addWidget(spadWriteButton_);
    spadLayout->addLayout(spadControls);
    auto *spadBody = new QHBoxLayout;
    auto *countGroup = new QGroupBox("开启数量", spadTab);
    countGroup->setFixedWidth(150);
    auto *countLayout = new QVBoxLayout(countGroup);
    for (int pattern = 0; pattern < 4; ++pattern) {
        auto *label = new QLabel(QString("Pattern %1\n0 / 100 已开启").arg(pattern), countGroup);
        label->setAlignment(Qt::AlignCenter); label->setMinimumHeight(66); label->setStyleSheet("background:#F2F2F7; border-radius:8px; font-weight:600;");
        countLayout->addWidget(label); spadCountLabels_.append(label);
    }
    countLayout->addStretch(); spadBody->addWidget(countGroup);
    spadPatternTabs_ = new QTabWidget(spadTab);
    for (int pattern = 0; pattern < 4; ++pattern) {
        auto *page = new QWidget(spadPatternTabs_); auto *grid = new QGridLayout(page);
        grid->setHorizontalSpacing(7); grid->setVerticalSpacing(7); grid->setContentsMargins(20, 16, 20, 16);
        grid->addWidget(new QLabel("地址\\bit", page), 0, 0);
        for (int column = 0; column < 10; ++column) grid->addWidget(new QLabel(QString("bit%1").arg(9 - column), page), 0, column + 1, Qt::AlignCenter);
        for (int row = 0; row < 10; ++row) {
            grid->addWidget(new QLabel(QString::number(pattern * 10 + row), page), row + 1, 0, Qt::AlignCenter);
            for (int column = 0; column < 10; ++column) {
                const int bit = 9 - column;
                auto *cell = new QToolButton(page); cell->setCheckable(true); cell->setText("●"); cell->setToolTip(QString("Pattern %1，地址 %2，bit%3").arg(pattern).arg(pattern * 10 + row).arg(bit));
                cell->setFixedSize(42, 34); cell->setProperty("spad", true); grid->addWidget(cell, row + 1, column + 1);
                spadCells_.append(cell);
                connect(cell, &QToolButton::toggled, this, [this, pattern](bool) {
                    int count = 0; for (int row = 0; row < 10; ++row) { quint16 v = spadRowValue(pattern, row); for (int bit = 0; bit < 10; ++bit) if (v & (1u << bit)) ++count; }
                    spadCountLabels_.at(pattern)->setText(QString("Pattern %1\n%2 / 100 已开启").arg(pattern).arg(count));
                });
            }
        }
        spadPatternTabs_->addTab(page, QString("Pattern %1").arg(pattern));
    }
    spadBody->addWidget(spadPatternTabs_, 1); spadLayout->addLayout(spadBody, 1);
    spadLog_ = new QPlainTextEdit(spadTab); spadLog_->setReadOnly(true); spadLog_->setMaximumBlockCount(2000); spadLog_->setMinimumHeight(180); spadLog_->setPlaceholderText("SPAD TX / RX / 回读校验日志"); spadLayout->addWidget(spadLog_);
    connect(spadReadButton_, &QPushButton::clicked, this, &MainWindow::readSpad);
    connect(spadClearButton_, &QPushButton::clicked, this, &MainWindow::clearCurrentSpadPattern);
    connect(spadWriteButton_, &QPushButton::clicked, this, &MainWindow::writeSpad);

    auto *distanceTab = new QScrollArea(tabs);
    distanceTab->setWidgetResizable(true); distanceTab->setFrameShape(QFrame::NoFrame);
    auto *distanceContent = new QWidget(distanceTab);
    auto *distanceLayout = new QVBoxLayout(distanceContent); distanceLayout->setContentsMargins(8, 8, 8, 8);
    distanceTab->setWidget(distanceContent);
    auto *distanceControls = new QHBoxLayout;
    distanceStreamButton_ = new QPushButton("开流", distanceTab); distanceStreamButton_->setProperty("primary", true);
    distanceMetric_ = new QComboBox(distanceTab);
    const QStringList metrics = {"real_dis", "sa_avg", "sa_cut", "icc_peak_out", "icc_ready", "ts_id",
                                 "ctd[0]", "va[0]", "csum[0]", "mdy[0]", "vld[0]",
                                 "ctd[1]", "va[1]", "csum[1]", "mdy[1]", "vld[1]",
                                 "ctd[2]", "va[2]", "csum[2]", "mdy[2]", "vld[2]",
                                 "temperture_code", "SNR", "hist_sta_dec_cnt", "map[0]", "map[1]", "map[2]", "map[3]",
                                 "real_scale[0]", "real_scale[1]", "real_scale[2]", "real_scale[3]",
                                 "temp_cali_fix", "offset_cali_fix", "csum_cali_fix", "xtalk_ins", "osc_cnt"};
    distanceMetric_->addItems(metrics); distanceMetric_->setCurrentText("real_dis");
    distanceStatus_ = new QLabel("未开流", distanceTab); distanceLatest_ = new QLabel("当前值：-", distanceTab); distanceFps_ = new QLabel("帧率：- fps", distanceTab);
    distanceControls->addWidget(distanceStreamButton_); distanceControls->addWidget(new QLabel("纵坐标:", distanceTab)); distanceControls->addWidget(distanceMetric_);
    distanceControls->addWidget(distanceLatest_); distanceControls->addWidget(distanceFps_); distanceControls->addStretch(); distanceControls->addWidget(distanceStatus_);
    distanceLayout->addLayout(distanceControls);
    distanceChart_ = new LineChartWidget(distanceTab); distanceLayout->addWidget(distanceChart_, 1);
    auto *distanceHint = new QLabel("横坐标为时间；开流命令 0x01，关流命令 0x02。最多保留最近 600 帧。", distanceTab);
    distanceHint->setStyleSheet("color:#6E6E73;"); distanceLayout->addWidget(distanceHint);
    connect(distanceStreamButton_, &QPushButton::clicked, this, &MainWindow::toggleDistanceStream);
    connect(distanceMetric_, &QComboBox::currentTextChanged, this, [this] { refreshDistanceChart(); });

    auto *heatmapTab = new QScrollArea(tabs); heatmapTab->setWidgetResizable(true); heatmapTab->setFrameShape(QFrame::NoFrame);
    auto *heatmapContent = new QWidget(heatmapTab); auto *heatmapLayout = new QVBoxLayout(heatmapContent); heatmapLayout->setContentsMargins(8, 8, 8, 8);
    heatmapTab->setWidget(heatmapContent);
    auto *heatmapControls = new QHBoxLayout;
    heatmapStartButton_ = new QPushButton("开始扫描", heatmapTab); heatmapStartButton_->setProperty("primary", true);
    heatmapStopButton_ = new QPushButton("停止扫描", heatmapTab); heatmapStopButton_->setEnabled(false);
    heatmapExportButton_ = new QPushButton("导出 CSV", heatmapTab);
    heatmapFramesSpin_ = new QSpinBox(heatmapTab); heatmapFramesSpin_->setRange(1, 10000); heatmapFramesSpin_->setValue(100); heatmapFramesSpin_->setSuffix(" 帧/点");
    heatmapMetric_ = new QComboBox(heatmapTab); heatmapMetric_->addItems(metrics); heatmapMetric_->setCurrentText("real_dis");
    heatmapPathEdit_ = new QLineEdit(dataFilePath("热力图", "csv"), heatmapTab); heatmapPathEdit_->setMinimumWidth(260);
    heatmapPathButton_ = new QPushButton("选择路径", heatmapTab);
    heatmapStatus_ = new QLabel("未开始", heatmapTab);
    heatmapControls->addWidget(heatmapStartButton_); heatmapControls->addWidget(heatmapStopButton_); heatmapControls->addWidget(heatmapExportButton_); heatmapControls->addWidget(new QLabel("每点采样:", heatmapTab)); heatmapControls->addWidget(heatmapFramesSpin_);
    heatmapControls->addWidget(new QLabel("统计字段:", heatmapTab)); heatmapControls->addWidget(heatmapMetric_); heatmapControls->addStretch(); heatmapControls->addWidget(heatmapStatus_);
    heatmapLayout->addLayout(heatmapControls);
    auto *heatmapSave = new QHBoxLayout; heatmapSave->addWidget(new QLabel("CSV 保存路径:", heatmapTab)); heatmapSave->addWidget(heatmapPathEdit_, 1); heatmapSave->addWidget(heatmapPathButton_); heatmapLayout->addLayout(heatmapSave);
    auto *heatmapHint = new QLabel("扫描会将 4 个 Pattern 配成同一单点 SPAD；每点开流采样并计算均值。横向列 0 在左，映射 bit9；纵向为 row 0–9。", heatmapTab);
    heatmapHint->setWordWrap(true); heatmapHint->setStyleSheet("color:#6E6E73;"); heatmapLayout->addWidget(heatmapHint);
    heatmapView_ = new HeatmapWidget(heatmapTab); heatmapLayout->addWidget(heatmapView_, 1);
    connect(heatmapStartButton_, &QPushButton::clicked, this, &MainWindow::startHeatmapScan);
    connect(heatmapStopButton_, &QPushButton::clicked, this, &MainWindow::stopHeatmapScan);
    connect(heatmapExportButton_, &QPushButton::clicked, this, &MainWindow::exportHeatmapCsv);
    connect(heatmapPathButton_, &QPushButton::clicked, this, &MainWindow::chooseHeatmapCsvPath);
    connect(heatmapPathEdit_, &QLineEdit::textEdited, this, [this] { heatmapPathCustom_ = true; });
    connect(moduleTypeEdit_, &QLineEdit::textChanged, this, [this] { refreshHeatmapDefaultPath(); });

    auto *oneGroup = new QGroupBox("单地址操作（支持 0x0000 ~ 0xFFFF，不受 2 KiB 范围限制）", central);
    auto *oneLayout = new QGridLayout(oneGroup);
    readAddress_ = new QLineEdit("0000", oneGroup);
    writeAddress_ = new QLineEdit("0000", oneGroup);
    writeValue_ = new QLineEdit("00000000", oneGroup);
    readAddress_->setPlaceholderText("例如 00F4");
    readValueDisplay_ = new QLineEdit(oneGroup);
    readValueDisplay_->setObjectName("readValueDisplay");
    readValueDisplay_->setReadOnly(true);
    readValueDisplay_->setPlaceholderText("读取结果显示在这里");
    writeAddress_->setPlaceholderText("例如 00F4");
    writeValue_->setPlaceholderText("例如 12345678");
    readButton_ = new QPushButton("读取", oneGroup);
    writeButton_ = new QPushButton("写入并校验", oneGroup);
    writeButton_->setProperty("primary", true);
    oneLayout->addWidget(new QLabel("读取地址:"), 0, 0);
    oneLayout->addWidget(readAddress_, 0, 1);
    oneLayout->addWidget(readButton_, 0, 2);
    oneLayout->addWidget(new QLabel("读取值:"), 0, 3);
    oneLayout->addWidget(readValueDisplay_, 0, 4);
    oneLayout->addWidget(new QLabel("写入地址:"), 1, 0);
    oneLayout->addWidget(writeAddress_, 1, 1);
    oneLayout->addWidget(new QLabel("写入值:"), 1, 2);
    oneLayout->addWidget(writeValue_, 1, 3);
    oneLayout->addWidget(writeButton_, 1, 4);
    histLayout->addWidget(oneGroup);
    connect(readButton_, &QPushButton::clicked, this, &MainWindow::readOne);
    connect(writeButton_, &QPushButton::clicked, this, &MainWindow::writeOne);

    auto *rangeGroup = new QGroupBox("批量操作（每次读/写 4 字节；写入后逐项回读校验）", central);
    auto *rangeLayout = new QGridLayout(rangeGroup);
    rangeStart_ = new QLineEdit("0000", rangeGroup);
    rangeEnd_ = new QLineEdit("0000", rangeGroup);
    stepSpin_ = new QSpinBox(rangeGroup);
    stepSpin_->setRange(1, 1024);
    stepSpin_->setValue(4);
    stepSpin_->setPrefix("0x");
    rangeValue_ = new QLineEdit("00000000", rangeGroup);
    rangeReadButton_ = new QPushButton("连续读取", rangeGroup);
    rangeWriteButton_ = new QPushButton("批量写入并校验", rangeGroup);
    rangeWriteButton_->setProperty("primary", true);
    rangeLayout->addWidget(new QLabel("起始地址:"), 0, 0);
    rangeLayout->addWidget(rangeStart_, 0, 1);
    rangeLayout->addWidget(new QLabel("结束地址:"), 0, 2);
    rangeLayout->addWidget(rangeEnd_, 0, 3);
    rangeLayout->addWidget(new QLabel("步长(字节):"), 0, 4);
    rangeLayout->addWidget(stepSpin_, 0, 5);
    rangeLayout->addWidget(rangeReadButton_, 0, 6);
    rangeLayout->addWidget(new QLabel("批量写入值:"), 1, 0);
    rangeLayout->addWidget(rangeValue_, 1, 1);
    rangeLayout->addWidget(rangeWriteButton_, 1, 2, 1, 2);
    histLayout->addWidget(rangeGroup);
    connect(rangeReadButton_, &QPushButton::clicked, this, &MainWindow::readRange);
    connect(rangeWriteButton_, &QPushButton::clicked, this, &MainWindow::writeRange);

    auto *allGroup = new QGroupBox("一键全量操作", central);
    auto *allLayout = new QGridLayout(allGroup);
    ramSizeSpin_ = new QSpinBox(allGroup);
    ramSizeSpin_->setRange(4, kMaxHistAddress + 1);
    ramSizeSpin_->setSingleStep(4);
    ramSizeSpin_->setValue(kDefaultRamSize);
    ramSizeSpin_->setSuffix(" 字节");
    allWriteValue_ = new QLineEdit("00000000", allGroup);
    allWriteValue_->setPlaceholderText("例如 00000001");
    readAllButton_ = new QPushButton("全部读取", allGroup);
    writeAllButton_ = new QPushButton("全部写入并校验", allGroup);
    writeAllButton_->setProperty("primary", true);
    mbistButton_ = new QPushButton("MBIST 全 RAM 检测", allGroup);
    mbistSn_ = new QLineEdit(allGroup);
    mbistSn_->setPlaceholderText("输入当前样品 SN，例如 DTS6005-001");
    exportMbistButton_ = new QPushButton("导出 MBIST XLSX", allGroup);
    allLayout->addWidget(new QLabel("RAM 大小:"), 0, 0);
    allLayout->addWidget(ramSizeSpin_, 0, 1);
    allLayout->addWidget(new QLabel("（从 0x0000 起，每 4 字节读/写一个值）"), 0, 2);
    allLayout->addWidget(readAllButton_, 0, 3);
    allLayout->addWidget(new QLabel("全部写入值:"), 1, 0);
    allLayout->addWidget(allWriteValue_, 1, 1);
    allLayout->addWidget(writeAllButton_, 1, 3);
    allLayout->addWidget(new QLabel("样品 SN:"), 2, 0);
    allLayout->addWidget(mbistSn_, 2, 1, 1, 2);
    allLayout->addWidget(mbistButton_, 2, 3);
    allLayout->addWidget(new QLabel("MBIST 规则:"), 3, 0);
    allLayout->addWidget(new QLabel("全写 AAAAAAAA 校验 → 全写 55555555 校验；显示全部地址"), 3, 1, 1, 2);
    allLayout->addWidget(exportMbistButton_, 3, 3);
    histLayout->addWidget(allGroup);
    connect(readAllButton_, &QPushButton::clicked, this, &MainWindow::readAll);
    connect(writeAllButton_, &QPushButton::clicked, this, &MainWindow::writeAll);
    connect(mbistButton_, &QPushButton::clicked, this, &MainWindow::runMbist);
    connect(exportMbistButton_, &QPushButton::clicked, this, &MainWindow::exportMbistXlsx);

    resultTable_ = new QTableWidget(0, 4, central);
    resultTable_->setHorizontalHeaderLabels({"地址", "期望值", "读取值", "结果"});
    resultTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    resultTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    resultTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    resultTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    resultTable_->setColumnWidth(0, 90);
    resultTable_->setColumnWidth(1, 125);
    resultTable_->setColumnWidth(2, 125);
    resultTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    resultTable_->setAlternatingRowColors(true);
    resultTable_->verticalHeader()->setVisible(false);
    resultTable_->setMinimumHeight(420);
    histLayout->addWidget(resultTable_, 1);
    exportButton_ = new QPushButton("导出结果为 TXT", central);
    histLayout->addWidget(exportButton_);
    connect(exportButton_, &QPushButton::clicked, this, &MainWindow::exportResults);

    log_ = new QPlainTextEdit(central);
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(2000);
    log_->setMinimumHeight(160);
    log_->setMaximumHeight(220);
    log_->setPlaceholderText("运行日志会显示在这里...");
    histLayout->addWidget(log_, 1);

    auto *registerTab = new QWidget(tabs);
    auto *registerTabLayout = new QVBoxLayout(registerTab);
    registerTabLayout->setContentsMargins(0, 0, 0, 0);
    auto *registerScroll = new QScrollArea(registerTab);
    registerScroll->setWidgetResizable(true);
    registerScroll->setFrameShape(QFrame::NoFrame);
    auto *registerContent = new QWidget(registerScroll);
    auto *registerLayout = new QVBoxLayout(registerContent);
    registerLayout->setContentsMargins(4, 4, 4, 4);
    registerLayout->setSpacing(12);
    registerScroll->setWidget(registerContent);
    registerTabLayout->addWidget(registerScroll);
    auto *registerGroup = new QGroupBox("DTS5024G 寄存器读写（32 位）", registerTab);
    auto *registerGrid = new QGridLayout(registerGroup);
    registerAddress_ = new QLineEdit("0000", registerGroup);
    registerAddress_->setPlaceholderText("0000 ~ FFFF");
    registerValue_ = new QLineEdit("00000000", registerGroup);
    registerValue_->setPlaceholderText("32 位十六进制值");
    registerReadValue_ = new QLineEdit(registerGroup);
    registerReadValue_->setReadOnly(true);
    registerReadValue_->setPlaceholderText("读取结果");
    registerReadButton_ = new QPushButton("读取寄存器", registerGroup);
    registerWriteButton_ = new QPushButton("写入并校验", registerGroup);
    registerWriteButton_->setProperty("primary", true);
    // 原始整寄存器控件仅供内部保存关联地址，不在界面暴露；用户只通过寄存器域操作。
    registerAddress_->hide();
    registerValue_->hide();
    registerReadValue_->hide();
    registerReadButton_->hide();
    registerWriteButton_->hide();
    registerField_ = new QComboBox(registerGroup);
    registerField_->setEditable(true);
    registerField_->setInsertPolicy(QComboBox::NoInsert);
    registerField_->setMaxVisibleItems(18);
    registerField_->setToolTip("输入字段名即可关联搜索，例如 upi_adc_en；下拉列表可使用鼠标滚轮滚动。");
    registerFieldValue_ = new QLineEdit("0", registerGroup);
    registerFieldValue_->setPlaceholderText("域值（十六进制）");
    registerFieldReadButton_ = new QPushButton("读域", registerGroup);
    registerFieldWriteButton_ = new QPushButton("写域并校验", registerGroup);
    registerFieldWriteButton_->setProperty("primary", true);
    registerStatus_ = new QLabel("输入或选择寄存器域后，可直接读写。", registerGroup);
    registerStatus_->setWordWrap(true);
    registerGrid->addWidget(new QLabel("寄存器域搜索:"), 0, 0);
    registerGrid->addWidget(registerField_, 0, 1, 1, 3);
    registerGrid->addWidget(new QLabel("域值:"), 0, 4);
    registerGrid->addWidget(registerFieldValue_, 0, 5);
    registerGrid->addWidget(registerFieldReadButton_, 1, 1);
    registerGrid->addWidget(registerFieldWriteButton_, 1, 2);
    registerGrid->addWidget(registerStatus_, 2, 0, 1, 6);
    registerLayout->addWidget(registerGroup);
    registerLog_ = new QPlainTextEdit(registerTab);
    registerLog_->setReadOnly(true);
    registerLog_->setMaximumBlockCount(2000);
    registerLog_->setPlaceholderText("寄存器域 TX / RX / 校验日志会显示在这里...");
    registerLayout->addWidget(registerLog_, 1);
    registerFields_ = {
        {"upi_mstart", 0x0000, 0, 0, "W1I"}, {"upi_mstop", 0x0000, 1, 1, "W1I"}, {"upi_istart", 0x0000, 4, 4, "W1I"},
        {"upi_istart_ready", 0x0000, 5, 5, "RO"}, {"upi_tdc_trim_start", 0x0000, 8, 8, "W1I"}, {"upi_tdc_trim_ready", 0x0000, 9, 9, "RO"},
        {"upi_tdc_trim_success", 0x0000, 10, 10, "RO"}, {"upi_tdc_calc_start", 0x0000, 12, 12, "W1I"}, {"upi_tdc_calc_ready", 0x0000, 13, 13, "RO"},
        {"upi_tdc_cali_start", 0x0000, 14, 14, "W1I"}, {"upi_tdc_cali_ready", 0x0000, 15, 15, "RO"},
        {"upi_ts_mode", 0x0004, 0, 0, "RW"}, {"upi_int_debug_mode", 0x0004, 1, 1, "RW"}, {"upi_meas_en", 0x0004, 2, 2, "RW"},
        {"upi_meas_num", 0x0004, 3, 3, "RW"}, {"upi_meas_th", 0x0004, 8, 15, "RW"}, {"upi_spad_on_mode", 0x0004, 16, 16, "RW"},
        {"upi_tb_depth", 0x0004, 20, 22, "RW"}, {"upi_tb_token", 0x0004, 24, 31, "RW"},
        {"upi_ext_event_num", 0x0008, 0, 17, "RW"}, {"upi_ext_expo_period", 0x0008, 18, 23, "RW"}, {"upi_ext_laser_period", 0x0008, 24, 31, "RW"},
        {"upi_tdc_delay", 0x000C, 0, 3, "RW"}, {"upi_spad_delay", 0x000C, 4, 5, "RW"}, {"upi_laser_delay", 0x000C, 6, 7, "RW"}, {"upi_prng_width", 0x000C, 8, 10, "RW"},
        {"upi_int_event_num", 0x0010, 0, 7, "RW"}, {"upi_istart_event_num", 0x0010, 8, 15, "RW"}, {"upi_int_laser_period", 0x0010, 16, 23, "RW"}, {"upi_int_expo_period", 0x0010, 24, 29, "RW"},
        {"upi_clk_gate_protect_num", 0x0014, 0, 3, "RW"}, {"upi_icc_clk_gate_en", 0x0014, 4, 4, "RW"}, {"upi_dsp_clk_gate_en", 0x0014, 5, 5, "RW"},
        {"upi_hist_clk_gate_en", 0x0014, 6, 6, "RW"}, {"upi_tdc_clk_gate_en", 0x0014, 7, 7, "RW"}, {"upi_temp_logic_reset", 0x0014, 8, 8, "RW"},
        {"upi_icc_logic_reset", 0x0014, 9, 9, "RW"}, {"upi_dsp_logic_reset", 0x0014, 10, 10, "RW"}, {"upi_tdc_logic_reset", 0x0014, 11, 11, "RW"}, {"upi_ctrl_logic_reset", 0x0014, 12, 12, "RW"},
        {"upi_hist_sta_dec_cnt", 0x0018, 0, 17, "RO"}, {"upi_interrupt_calc", 0x001C, 0, 0, "RO"}, {"upi_interrupt_calc_wc", 0x001C, 1, 1, "W1I"}, {"upi_result_interrupt_mask", 0x001C, 2, 2, "RW"},
        {"upi_tdc_raw_err", 0x0020, 0, 0, "RI"}, {"upi_fault_ot_int", 0x0020, 4, 4, "RI"}, {"upi_hist_sta_ovf_fixerr", 0x0020, 8, 8, "RI"},
        {"upi_qch_spad_ext_wr", 0x0024, 0, 0, "RW"}, {"upi_qch_spad_ext_addr", 0x0024, 4, 9, "WI"}, {"upi_qch_spad_ext_data", 0x0028, 0, 9, "RW_U"}, {"upi_qch_spad_int", 0x0028, 16, 19, "RW"},
        {"upi_scale_hist", 0x002C, 0, 4, "RW"}, {"upi_tdc_cali_pf_en", 0x002C, 5, 5, "RW"}, {"upi_stop_int_sel", 0x002C, 6, 6, "RW"}, {"upi_tdc_compress_en", 0x002C, 7, 7, "RW"}, {"upi_tdc_map_en", 0x002C, 10, 10, "RW"}, {"upi_tdc_map_frac_en", 0x002C, 11, 11, "RW"}, {"upi_tdc_bin_width", 0x002C, 12, 21, "RW"},
        {"upi_tdc_subfix", 0x0030, 0, 7, "RW"}, {"upi_scale_trim", 0x0030, 8, 12, "RW"}, {"upi_tdc_trim_time", 0x0030, 13, 14, "RW"}, {"upi_tdc_cnt_f_mod", 0x0030, 16, 25, "RW"},
        {"upi_tdc_trim", 0x0034, 0, 4, "RW_U"}, {"upi_tdc_map_scale", 0x0034, 5, 17, "RW_U"}, {"upi_tdc_scale_real", 0x0034, 18, 30, "RW_U"},
        {"upi_tdc_cnt_f", 0x0044, 0, 13, "RO"}, {"upi_tdc_qmin", 0x0044, 14, 15, "RW"}, {"upi_tdc_en", 0x0044, 16, 16, "RW"}, {"upi_tdc_adjust", 0x0044, 24, 27, "RW"},
        {"upi_dsp_sp_en", 0x0054, 0, 1, "RW"}, {"upi_dsp_sa_sub_en", 0x0054, 2, 2, "RW"}, {"upi_dsp_recal_en", 0x0054, 3, 3, "RW"}, {"upi_dsp_peak_tx_sel", 0x0054, 4, 4, "RW"}, {"upi_dsp_bdy_sel", 0x0054, 5, 5, "RW"}, {"upi_dsp_sa_scale", 0x0054, 8, 15, "RW"}, {"upi_dsp_sa_sub_fix", 0x0054, 16, 23, "RW"}, {"upi_fir_stage", 0x0054, 24, 27, "RW"},
        {"upi_hist_sta_ovf_thd", 0x0058, 0, 13, "RW"}, {"upi_hist_sta_ovf_fixen", 0x0058, 16, 16, "RW"},
        {"upi_dsp_peak_csum_min", 0x005C, 0, 15, "RW"}, {"upi_dsp_peak_min", 0x005C, 16, 25, "RW"},
        {"upi_dsp_calnum_left", 0x0068, 0, 6, "RW"}, {"upi_dsp_calnum_right", 0x0068, 8, 14, "RW"}, {"upi_sa_calnum_left", 0x0068, 16, 22, "RW"}, {"upi_sa_calnum_right", 0x0068, 24, 30, "RW"},
        {"upi_fir_coef0", 0x006C, 0, 9, "RW"}, {"upi_fir_coef1", 0x006C, 10, 20, "RW"}, {"upi_fir_coef2", 0x006C, 21, 31, "RW"},
        {"upi_dsp_sa_range_min", 0x0098, 0, 9, "RW"}, {"upi_dsp_sa_range_max", 0x0098, 12, 21, "RW"}, {"upi_dsp_sa_fpt_range", 0x0098, 24, 31, "RW"},
        {"upi_dsp_sa_avg", 0x009C, 0, 15, "RO"}, {"upi_dsp_sa_cut", 0x009C, 16, 25, "RO"}, {"upi_icc_peak_out", 0x00A0, 0, 13, "RO"}, {"upi_icc_cal_ready", 0x00A0, 16, 16, "RO"}, {"upi_ts_id", 0x00A0, 24, 25, "RO"},
        {"upi_icc_restart", 0x00C8, 0, 0, "W1I"}, {"upi_icc_thd_diff", 0x00C8, 4, 13, "RW"}, {"upi_icc_alpha0", 0x00C8, 16, 19, "RW"}, {"upi_icc_alpha1", 0x00C8, 20, 23, "RW"},
        {"upi_icc_filt_time", 0x00CC, 0, 11, "RW"}, {"upi_icc_filt_th", 0x00CC, 16, 27, "RW"},
        {"upi_adc_en", 0x00D0, 0, 0, "RW"}, {"upi_cp_en", 0x00D0, 1, 1, "RW"}, {"upi_cp_adjust_en", 0x00D0, 2, 2, "RW"}, {"upi_adc_cont_mode", 0x00D0, 3, 3, "RW"}, {"upi_adc_smpl_time", 0x00D0, 4, 13, "RW"}, {"upi_adc_data_comp_en", 0x00D0, 14, 14, "RW"}, {"upi_adc_ch", 0x00D0, 16, 18, "RW"},
        {"upi_adc_filter_en", 0x00D4, 0, 0, "RW"}, {"upi_adc_alpha", 0x00D4, 1, 3, "RW"}, {"upi_adc_thd_diff", 0x00D4, 4, 13, "RW"}, {"upi_adc_filt_time", 0x00D4, 16, 23, "RW"}, {"upi_adc_filt_th", 0x00D4, 24, 31, "RW"},
        {"upi_adc_start", 0x00D8, 0, 0, "W1I"}, {"upi_adc_stop", 0x00D8, 1, 1, "W1I"}, {"upi_adc_smpl_ready", 0x00D8, 4, 4, "RO"}, {"upi_adc_smpl_data", 0x00D8, 8, 17, "RO"},
        {"upi_cp_fast", 0x00DC, 0, 0, "RW"}, {"upi_cp_s0", 0x00DC, 1, 1, "RW"}, {"upi_cp_s1", 0x00DC, 2, 2, "RW"}, {"upi_cp_s2", 0x00DC, 3, 3, "RW"}, {"upi_dac_data_max", 0x00DC, 4, 13, "RW"}, {"upi_dac_data", 0x00DC, 16, 25, "RW_U"},
        {"upi_temp_comp_offset", 0x00E0, 0, 9, "RW"}, {"upi_temp_comp_slope", 0x00E0, 10, 19, "RW"}, {"upi_temp_comp_t1", 0x00E0, 20, 29, "RW"},
        {"upi_fault_ot_sd_en", 0x00E4, 0, 0, "RW"}, {"upi_adc_temp_hth", 0x00E4, 1, 10, "RW"}, {"upi_adc_temp_lth", 0x00E4, 11, 20, "RW"}, {"upi_otp_dac_offset", 0x00E4, 21, 24, "RW"},
        {"upi_dac_data_ramp_time", 0x00E8, 0, 7, "RW"}, {"upi_dac_data_ramp_step", 0x00E8, 8, 17, "RW"},
        {"upi_ldd_predrv_en", 0x00EC, 0, 0, "RW"}, {"upi_ldd_pro", 0x00EC, 1, 1, "RW"}, {"upi_ldd_pw_mode", 0x00EC, 2, 2, "RW"}, {"upi_ldd_pw", 0x00EC, 4, 5, "RW"}, {"upi_ldd_drv", 0x00EC, 8, 11, "RW"}, {"upi_ldd_bias", 0x00EC, 12, 15, "RW"}
    };
    const auto loadFields = [this] {
        registerField_->clear();
        for (int index = 0; index < registerFields_.size(); ++index) {
            const RegisterField &field = registerFields_.at(index);
            registerField_->addItem(QString("%1 · %2 [%3:%4] %5")
                                    .arg(hex(field.address, 4), field.name).arg(field.msb).arg(field.lsb).arg(field.access), index);
        }
    };
    connect(registerReadButton_, &QPushButton::clicked, this, &MainWindow::readRegister);
    connect(registerWriteButton_, &QPushButton::clicked, this, &MainWindow::writeRegister);
    connect(registerFieldReadButton_, &QPushButton::clicked, this, &MainWindow::readRegisterField);
    connect(registerFieldWriteButton_, &QPushButton::clicked, this, &MainWindow::writeRegisterField);
    connect(registerField_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        if (const RegisterField *field = selectedRegisterField()) {
            registerAddress_->setText(QString("%1").arg(field->address, 4, 16, QLatin1Char('0')).toUpper());
            registerStatus_->setText(QString("字段 %1：bit[%2:%3]，%4").arg(field->name).arg(field->msb).arg(field->lsb).arg(field->access));
        }
    });
    registerAddress_->setText("0000");
    loadFields();
    auto *fieldCompleter = new QCompleter(registerField_->model(), registerField_);
    fieldCompleter->setCaseSensitivity(Qt::CaseInsensitive);
    fieldCompleter->setFilterMode(Qt::MatchContains);
    fieldCompleter->setCompletionMode(QCompleter::PopupCompletion);
    registerField_->setCompleter(fieldCompleter);
    connect(fieldCompleter, QOverload<const QString &>::of(&QCompleter::activated), this, [this](const QString &text) {
        const int item = registerField_->findText(text, Qt::MatchExactly);
        if (item >= 0) registerField_->setCurrentIndex(item);
    });

    tabs->addTab(histTab, "Hist RAM / MBIST");
    tabs->addTab(histogramTab, "直方图 (0x07)");
    tabs->addTab(distanceTab, "实时折线图");
    tabs->addTab(heatmapTab, "扫描热力图");
    tabs->addTab(staticTab, "顶板静态区");
    tabs->addTab(spadTab, "SPAD 配置");
    tabs->addTab(registerTab, "6005 寄存器");
    layout->addWidget(tabs, 1);
    central->setMinimumWidth(880);
    auto *rootScroll = new QScrollArea(this);
    rootScroll->setWidgetResizable(true); rootScroll->setFrameShape(QFrame::NoFrame); rootScroll->setWidget(central);
    setCentralWidget(rootScroll);
    status_ = new QLabel("未连接", this);
    statusBar()->addWidget(status_);
    setMinimumSize(760, 540);
    resize(1040, 820);
    setWindowTitle("DTS6005 调试工具");
}

void MainWindow::appendLog(const QString &message) {
    const QString line = QString("[%1] %2").arg(QDateTime::currentDateTime().toString("HH:mm:ss.zzz"), message);
    log_->appendPlainText(line);
    if (registerLog_) registerLog_->appendPlainText(line);
    if (staticLog_) staticLog_->appendPlainText(line);
    if (spadLog_) spadLog_->appendPlainText(line);
    if (histogramLog_) histogramLog_->appendPlainText(line);
}

QString MainWindow::dataFilePath(const QString &dataType, const QString &extension) const {
    auto token = [](QString value) {
        const int separator = value.indexOf(QStringLiteral("："));
        if (separator >= 0) value = value.mid(separator + 1);
        value = value.trimmed();
        value.replace(QRegularExpression("[\\\\/:*?\"<>|\\s]+"), "-");
        return value.isEmpty() ? QString("未读取") : value;
    };
    const QString moduleType = moduleTypeEdit_ ? token(moduleTypeEdit_->text()) : "DTS6005";
    const QString sn = snLabel_ ? token(snLabel_->text()) : "未读取";
    const QString bottomVersion = versionLabel_ ? token(versionLabel_->text()) : "未读取";
    const QString topVersion = topVersionLabel_ ? token(topVersionLabel_->text()) : "未读取";
    return QDir::homePath() + '/' + QString("%1_%2_%3_%4_%5.%6").arg(moduleType, dataType, sn, bottomVersion, topVersion, extension);
}

void MainWindow::refreshHeatmapDefaultPath() {
    if (heatmapPathEdit_ && !heatmapPathCustom_) heatmapPathEdit_->setText(dataFilePath("热力图", "csv"));
}

void MainWindow::refreshPorts() {
    const QString selected = portBox_->currentData().toString();
    portBox_->clear();
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts())
        portBox_->addItem(QString("%1 (%2)").arg(info.portName(), info.description()), info.portName());
    const int index = portBox_->findData(selected);
    if (index >= 0) portBox_->setCurrentIndex(index);
    appendLog(QString("发现 %1 个串口").arg(portBox_->count()));
}

void MainWindow::togglePort() {
    if (serial_.isOpen()) {
        serial_.close();
        distanceStreaming_ = false; distanceStopPending_ = false;
        if (distanceStreamButton_) distanceStreamButton_->setText("开流");
        if (distanceStatus_) distanceStatus_->setText("串口已关闭");
        openButton_->setText("打开串口");
        status_->setText("未连接");
        appendLog("串口已关闭");
        return;
    }
    if (portBox_->currentData().toString().isEmpty()) {
        QMessageBox::warning(this, "无法打开", "没有可用串口。");
        return;
    }
    serial_.setPortName(portBox_->currentData().toString());
    serial_.setBaudRate(baudBox_->currentText().toInt());
    serial_.setDataBits(QSerialPort::Data8);
    serial_.setParity(QSerialPort::NoParity);
    serial_.setStopBits(QSerialPort::OneStop);
    serial_.setFlowControl(QSerialPort::NoFlowControl);
    if (!serial_.open(QIODevice::ReadWrite)) {
        QMessageBox::critical(this, "打开失败", serial_.errorString());
        appendLog(QString("打开失败：%1").arg(serial_.errorString()));
        return;
    }
    openButton_->setText("关闭串口");
    status_->setText(QString("已连接 %1 @ %2").arg(serial_.portName(), baudBox_->currentText()));
    appendLog(status_->text());
    autoReadSpadPending_ = true;
    autoReadStaticPending_ = true;
    requestBoardVersion();
}

bool MainWindow::parseHex16(const QLineEdit *edit, quint16 *value, const QString &name, bool enforceHistRange) const {
    bool ok = false;
    QString text = edit->text().trimmed();
    text.remove("0x", Qt::CaseInsensitive);
    const uint result = text.toUInt(&ok, 16);
    if (!ok || result > 0xFFFF || (enforceHistRange && result > kMaxHistAddress)) {
        const QString range = enforceHistRange ? "0000 ~ 07FF" : "0000 ~ FFFF";
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", name + "必须是 " + range + " 的十六进制地址。");
        return false;
    }
    *value = static_cast<quint16>(result);
    return true;
}

bool MainWindow::parseHex32(const QLineEdit *edit, quint32 *value, const QString &name) const {
    bool ok = false;
    QString text = edit->text().trimmed();
    text.remove("0x", Qt::CaseInsensitive);
    const quint64 result = text.toULongLong(&ok, 16);
    if (!ok || result > 0xFFFFFFFFull) {
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", name + "必须是 8 位以内的十六进制数。");
        return false;
    }
    *value = static_cast<quint32>(result);
    return true;
}

bool MainWindow::makeRange(const QLineEdit *startEdit, const QLineEdit *endEdit, QVector<quint16> *addresses) const {
    quint16 start = 0, end = 0;
    if (!parseHex16(startEdit, &start, "起始地址") || !parseHex16(endEdit, &end, "结束地址")) return false;
    if (start > end) {
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", "起始地址不能大于结束地址。");
        return false;
    }
    const int step = stepSpin_->value();
    if (end - start < 3) {
        QMessageBox::warning(const_cast<MainWindow *>(this), "输入错误", "范围至少应容纳一个 4 字节值。");
        return false;
    }
    addresses->clear();
    for (int address = start; address + 3 <= end; address += step)
        addresses->append(static_cast<quint16>(address));
    if (addresses->isEmpty()) return false;
    return true;
}

bool MainWindow::makeAllRange(QVector<quint16> *addresses) const {
    const int ramSize = ramSizeSpin_->value();
    addresses->clear();
    addresses->reserve(ramSize / 4);
    for (int address = 0; address + 3 < ramSize; address += 4)
        addresses->append(static_cast<quint16>(address));
    return !addresses->isEmpty();
}

quint16 MainWindow::crc16Modbus(const QByteArray &data) {
    quint16 crc = 0xFFFF;
    for (const char c : data) {
        crc ^= static_cast<quint8>(c);
        for (int i = 0; i < 8; ++i)
            crc = (crc & 1) ? static_cast<quint16>((crc >> 1) ^ 0xA001) : static_cast<quint16>(crc >> 1);
    }
    return crc;
}

QByteArray MainWindow::makeFrame(quint8 cmd, const QByteArray &data, quint8 channel) const {
    QByteArray frame;
    frame.append(char(kHead));
    frame.append(char(kDeviceId));
    frame.append(char(kDeviceType));
    frame.append(char(cmd));
    frame.append(char(channel));
    frame.append(char((data.size() >> 8) & 0xFF));
    frame.append(char(data.size() & 0xFF));
    frame.append(data);
    const quint16 crc = crc16Modbus(frame);
    frame.append(char((crc >> 8) & 0xFF)); // Protocol sends CRC high byte first.
    frame.append(char(crc & 0xFF));
    return frame;
}

void MainWindow::requestBoardVersion() {
    const QByteArray frame = makeFrame(0x0A, {});
    versionRequestPending_ = serial_.write(frame) == frame.size();
    versionLabel_->setText(versionRequestPending_ ? "版本：正在读取..." : "版本：读取发送失败");
    appendLog("TX GETVERSION " + QString(frame.toHex(' ').toUpper()));
    QTimer::singleShot(kTimeoutMs, this, [this] {
        if (versionRequestPending_) { versionRequestPending_ = false; versionLabel_->setText("版本：读取超时"); appendLog("GETVERSION 超时"); requestBoardSn(); }
    });
}

void MainWindow::requestBoardSn() {
    if (!serial_.isOpen()) return;
    const QByteArray frame = makeFrame(0xFC, {});
    snRequestPending_ = serial_.write(frame) == frame.size();
    snLabel_->setText(snRequestPending_ ? "SN：正在读取..." : "SN：读取发送失败");
    appendLog("TX GET_SN " + QString(frame.toHex(' ').toUpper()));
    QTimer::singleShot(kSnTimeoutMs, this, [this] {
        if (!snRequestPending_) return;
        snRequestPending_ = false; snLabel_->setText("SN：读取超时"); appendLog("GET_SN 超时");
        if (autoReadSpadPending_) { autoReadSpadPending_ = false; readSpad(); }
    });
}

void MainWindow::toggleDistanceStream() {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (!distanceStreaming_) {
        if (operation_ != Operation::None || versionRequestPending_ || staticPendingCmd_) { QMessageBox::warning(this, "正在运行", "请等待当前通信任务结束。"); return; }
        const QByteArray frame = makeFrame(0x01, {});
        if (serial_.write(frame) != frame.size()) { appendLog("实时开流发送失败"); return; }
        distanceSamples_.clear(); distanceFrameTimes_.clear(); distanceFpsClock_.start(); distanceStreaming_ = true; distanceStopPending_ = false;
        distanceStreamButton_->setText("关流"); distanceStatus_->setText("已开流，等待数据..."); distanceLatest_->setText("当前值：-"); distanceFps_->setText("帧率：0.0 fps");
        refreshDistanceChart(); appendLog("TX STREAM OPEN " + QString(frame.toHex(' ').toUpper()));
    } else if (!distanceStopPending_) {
        const QByteArray frame = makeFrame(0x02, {});
        if (serial_.write(frame) != frame.size()) { appendLog("实时关流发送失败"); return; }
        distanceStopPending_ = true; distanceStatus_->setText("正在关流..."); appendLog("TX STREAM CLOSE " + QString(frame.toHex(' ').toUpper()));
    }
}

void MainWindow::refreshDistanceChart() {
    if (!distanceChart_ || !distanceMetric_) return;
    const QString metric = distanceMetric_->currentText(); QVector<double> values; values.reserve(distanceSamples_.size());
    for (const auto &sample : distanceSamples_) values.append(sample.value(metric));
    distanceChart_->setSeries(values, metric);
    if (!values.isEmpty()) distanceLatest_->setText(QString("当前值：%1 = %2").arg(metric).arg(values.back(), 0, 'g', 8));
}

bool MainWindow::consumeDistanceFrame(const QByteArray &frame) {
    if (frame.size() < 9) return false;
    const quint16 crc = (static_cast<quint8>(frame.at(frame.size() - 2)) << 8) | static_cast<quint8>(frame.back());
    if (crc16Modbus(frame.left(frame.size() - 2)) != crc) { appendLog("实时数据 CRC 错误"); return true; }
    const quint8 cmd = static_cast<quint8>(frame[3]);
    const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]);
    const QByteArray data = frame.mid(7, length);
    if (cmd == 0x02 && distanceStopPending_ && length == 1) {
        distanceStopPending_ = false; distanceStreaming_ = false; distanceStreamButton_->setText("开流");
        distanceStatus_->setText(static_cast<quint8>(data[0]) == 0 ? "已关流" : "关流失败"); return true;
    }
    if (cmd != 0x01 || length != 93) return false;
    auto u8 = [&data](int off) { return static_cast<quint8>(data.at(off)); };
    auto u16 = [&u8](int off) { return static_cast<double>(u8(off) | (static_cast<quint16>(u8(off + 1)) << 8)); };
    auto u32 = [&u8](int off) { return static_cast<double>(static_cast<quint32>(u8(off)) | (static_cast<quint32>(u8(off + 1)) << 8) | (static_cast<quint32>(u8(off + 2)) << 16) | (static_cast<quint32>(u8(off + 3)) << 24)); };
    auto f32 = [&data](int off) { float value = 0; std::memcpy(&value, data.constData() + off, sizeof(value)); return static_cast<double>(value); };
    QHash<QString, double> sample;
    sample.insert("real_dis", f32(0)); sample.insert("sa_avg", u16(4)); sample.insert("sa_cut", u16(6)); sample.insert("icc_peak_out", u16(8)); sample.insert("icc_ready", u8(10)); sample.insert("ts_id", u8(11));
    for (int i = 0, off = 12; i < 3; ++i, off += 13) {
        sample.insert(QString("ctd[%1]").arg(i), u16(off)); sample.insert(QString("va[%1]").arg(i), u16(off + 2));
        sample.insert(QString("csum[%1]").arg(i), u32(off + 4)); sample.insert(QString("mdy[%1]").arg(i), u32(off + 8)); sample.insert(QString("vld[%1]").arg(i), u8(off + 12));
    }
    sample.insert("temperture_code", u16(51)); sample.insert("SNR", u16(53)); sample.insert("hist_sta_dec_cnt", u32(55));
    for (int i = 0; i < 4; ++i) { sample.insert(QString("map[%1]").arg(i), u16(59 + i * 2)); sample.insert(QString("real_scale[%1]").arg(i), u16(67 + i * 2)); }
    sample.insert("temp_cali_fix", f32(75)); sample.insert("offset_cali_fix", f32(79)); sample.insert("csum_cali_fix", f32(83)); sample.insert("xtalk_ins", u32(87)); sample.insert("osc_cnt", u16(91));
    distanceSamples_.append(sample); if (distanceSamples_.size() > 600) distanceSamples_.remove(0, distanceSamples_.size() - 600);
    const qint64 now = distanceFpsClock_.isValid() ? distanceFpsClock_.elapsed() : 0;
    distanceFrameTimes_.append(now);
    while (!distanceFrameTimes_.isEmpty() && distanceFrameTimes_.front() < now - 1000) distanceFrameTimes_.removeFirst();
    const double windowSeconds = qMax(0.001, qMin(1.0, now / 1000.0));
    distanceFps_->setText(QString("帧率：%1 fps").arg(distanceFrameTimes_.size() / windowSeconds, 0, 'f', 1));
    distanceStatus_->setText(QString("接收 %1 帧").arg(distanceSamples_.size())); refreshDistanceChart(); return true;
}

bool MainWindow::consumeHeatmapFrame(const QByteArray &frame) {
    if (frame.size() < 9) return false;
    const quint16 crc = (static_cast<quint8>(frame.at(frame.size() - 2)) << 8) | static_cast<quint8>(frame.back());
    if (crc16Modbus(frame.left(frame.size() - 2)) != crc) { appendLog("热力图数据 CRC 错误"); return true; }
    const quint8 cmd = static_cast<quint8>(frame[3]); const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]); const QByteArray data = frame.mid(7, length);
    if (cmd == 0x02 && heatmapStopPending_ && length == 1) {
        heatmapStreaming_ = false; heatmapStopPending_ = false;
        if (static_cast<quint8>(data[0]) != 0) { finishHeatmap("热力图关流失败", true); return true; }
        if (heatmapCancelled_) finishHeatmap("热力图扫描已停止"); else finishHeatmapPoint();
        return true;
    }
    if (cmd != 0x01 || length != 93 || heatmapStopPending_) return false;
    const double value = streamMetricValue(data, heatmapMetric_->currentText());
    if (std::isfinite(value)) { heatmapSum_ += value; ++heatmapFrames_; }
    heatmapStatus_->setText(QString("%1/100：%2/%3 帧").arg(heatmapPoint_ + 1).arg(heatmapFrames_).arg(heatmapFramesSpin_->value()));
    if (heatmapFrames_ >= heatmapFramesSpin_->value()) {
        const QByteArray close = makeFrame(0x02, {}); if (serial_.write(close) != close.size()) { finishHeatmap("热力图关流发送失败", true); return true; }
        heatmapStopPending_ = true; appendLog("TX HEATMAP CLOSE " + QString(close.toHex(' ').toUpper()));
    }
    return true;
}

void MainWindow::startHeatmapScan() {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (operation_ != Operation::None || distanceStreaming_ || distanceStopPending_ || heatmapStreaming_) { QMessageBox::warning(this, "正在运行", "请先结束当前通信任务或实时开流。"); return; }
    heatmapValues_.fill(std::numeric_limits<double>::quiet_NaN(), 100); heatmapPoint_ = 0; heatmapFrames_ = 0; heatmapSum_ = 0; heatmapCancelled_ = false;
    setBusy(true);
    heatmapStartButton_->setEnabled(false); heatmapStopButton_->setEnabled(true); heatmapFramesSpin_->setEnabled(false); heatmapMetric_->setEnabled(false);
    heatmapView_->setValues(heatmapValues_, heatmapPoint_); appendLog(QString("热力图扫描开始：100 点，每点 %1 帧，字段 %2").arg(heatmapFramesSpin_->value()).arg(heatmapMetric_->currentText()));
    configureHeatmapSpad();
}

void MainWindow::stopHeatmapScan() {
    heatmapCancelled_ = true;
    if (heatmapStreaming_ && !heatmapStopPending_) {
        const QByteArray frame = makeFrame(0x02, {}); serial_.write(frame); heatmapStopPending_ = true; appendLog("TX HEATMAP CLOSE " + QString(frame.toHex(' ').toUpper()));
    }
    heatmapStatus_->setText("正在停止...");
}

void MainWindow::configureHeatmapSpad() {
    if (heatmapCancelled_) { finishHeatmap("热力图扫描已停止"); return; }
    const int row = heatmapPoint_ / 10, col = heatmapPoint_ % 10; const quint16 oneBit = static_cast<quint16>(1u << (9 - col));
    QVector<Request> requests;
    if (heatmapPoint_ == 0) {
        // 首点清空全部图样并设置目标点，确保扫描从已知状态开始。
        requests.reserve(81); requests.append({0x0024, 1, true, true});
        for (int pattern = 0; pattern < 4; ++pattern) for (int r = 0; r < 10; ++r) {
            requests.append({0x0028, static_cast<quint32>(r == row ? oneBit : 0), true, true}); requests.append({0x0024, (static_cast<quint32>(pattern * 10 + r) << 4) | 1u, true, true});
        }
    } else {
        // 后续只更新上一点和当前点：每个 Pattern 4 次写入，避免重复写 10 行。
        const int previousRow = (heatmapPoint_ - 1) / 10;
        requests.reserve(16);
        for (int pattern = 0; pattern < 4; ++pattern) {
            requests.append({0x0028, 0, true, true}); requests.append({0x0024, (static_cast<quint32>(pattern * 10 + previousRow) << 4) | 1u, true, true});
            requests.append({0x0028, oneBit, true, true}); requests.append({0x0024, (static_cast<quint32>(pattern * 10 + row) << 4) | 1u, true, true});
        }
    }
    operation_ = Operation::HeatmapConfigure; queue_ = requests; queueIndex_ = 0; failedCount_ = 0;
    heatmapStatus_->setText(QString("配置 %1/100：row %2，col %3").arg(heatmapPoint_ + 1).arg(row).arg(col));
    appendLog(QString("热力图 SPAD %1/100：4 Pattern 同步设置 row=%2 col=%3(bit%4)，%5配置").arg(heatmapPoint_ + 1).arg(row).arg(col).arg(9 - col).arg(heatmapPoint_ == 0 ? "全量" : "增量")); sendNext();
}

void MainWindow::startHeatmapStream() {
    if (heatmapCancelled_) { finishHeatmap("热力图扫描已停止"); return; }
    const QByteArray frame = makeFrame(0x01, {});
    if (serial_.write(frame) != frame.size()) { finishHeatmap("热力图开流发送失败", true); return; }
    heatmapFrames_ = 0; heatmapSum_ = 0; heatmapStreaming_ = true; heatmapStopPending_ = false;
    appendLog("TX HEATMAP OPEN " + QString(frame.toHex(' ').toUpper()));
}

void MainWindow::finishHeatmapPoint() {
    const double avg = heatmapFrames_ ? heatmapSum_ / heatmapFrames_ : std::numeric_limits<double>::quiet_NaN();
    heatmapValues_[heatmapPoint_] = avg; appendLog(QString("热力图 %1/100 完成：%2 帧，%3 平均=%4").arg(heatmapPoint_ + 1).arg(heatmapFrames_).arg(heatmapMetric_->currentText()).arg(avg, 0, 'g', 9));
    heatmapView_->setValues(heatmapValues_, heatmapPoint_); ++heatmapPoint_;
    if (heatmapPoint_ >= 100) { finishHeatmap("热力图扫描完成：100 个 SPAD"); return; }
    configureHeatmapSpad();
}

void MainWindow::finishHeatmap(const QString &message, bool failed) {
    heatmapStreaming_ = false; heatmapStopPending_ = false; operation_ = Operation::None; queue_.clear(); timeout_.stop(); setBusy(false);
    heatmapStartButton_->setEnabled(true); heatmapStopButton_->setEnabled(false); heatmapFramesSpin_->setEnabled(true); heatmapMetric_->setEnabled(true);
    heatmapStatus_->setText(failed ? "扫描失败" : message); appendLog(message);
}

void MainWindow::exportHeatmapCsv() {
    refreshHeatmapDefaultPath();
    QString path = heatmapPathEdit_->text().trimmed();
    if (path.isEmpty()) { QMessageBox::warning(this, "缺少路径", "请先输入 CSV 保存路径，或点击“选择路径”。"); return; }
    if (!path.endsWith(".csv", Qt::CaseInsensitive)) path += ".csv";
    heatmapPathEdit_->setText(path);
    QFile file(path); if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) { QMessageBox::critical(this, "导出失败", file.errorString()); return; }
    QTextStream out(&file); out.setEncoding(QStringConverter::Utf8);
    out << "field," << heatmapMetric_->currentText() << "\n";
    out << "frames_per_point," << heatmapFramesSpin_->value() << "\n";
    out << "row\\column";
    for (int col = 0; col < 10; ++col) out << ',' << col;
    out << "\nbit";
    for (int col = 0; col < 10; ++col) out << ',' << (9 - col);
    out << '\n';
    for (int row = 0; row < 10; ++row) {
        out << row;
        for (int col = 0; col < 10; ++col) {
            const int index = row * 10 + col;
            const double value = index < heatmapValues_.size() ? heatmapValues_.at(index) : std::numeric_limits<double>::quiet_NaN();
            out << ','; if (std::isfinite(value)) out << QString::number(value, 'g', 12);
        }
        out << '\n';
    }
    appendLog("热力图 CSV 已导出：" + path);
    heatmapStatus_->setText("CSV 已导出");
}

void MainWindow::chooseHeatmapCsvPath() {
    QFileDialog dialog(this, "选择热力图 CSV 保存位置", heatmapPathEdit_->text(), "CSV 文件 (*.csv)");
    dialog.setAcceptMode(QFileDialog::AcceptSave); dialog.setDefaultSuffix("csv"); dialog.setOption(QFileDialog::DontUseNativeDialog, true);
    if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty()) { heatmapPathCustom_ = true; heatmapPathEdit_->setText(dialog.selectedFiles().first()); }
}

void MainWindow::readStaticArea() {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (staticPendingCmd_ || operation_ != Operation::None || versionRequestPending_ || snRequestPending_) { QMessageBox::information(this, "通信忙", "正在读取版本、SN 或 SPAD 配置，请等待当前通信完成后再读取静态区。"); return; }
    const QByteArray frame = makeFrame(0xE6, {}); staticPendingCmd_ = 0xE6; serial_.write(frame); appendLog("TX STATIC READ " + QString(frame.toHex(' ').toUpper()));
}
void MainWindow::writeStaticArea() {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (staticPendingCmd_ || operation_ != Operation::None || versionRequestPending_ || snRequestPending_) { QMessageBox::information(this, "通信忙", "请等待当前通信完成后再写入静态区。"); return; }
    QString cleaned = staticAreaEdit_->toPlainText(); cleaned.remove(QRegularExpression("[^0-9A-Fa-f]"));
    if (cleaned.size() != 176) { QMessageBox::warning(this, "数据长度", "静态区写入需要输入完整 88 字节（176 个十六进制字符）。"); return; }
    const QByteArray data = QByteArray::fromHex(cleaned.toLatin1()); const QByteArray frame = makeFrame(0xE4, data);
    staticPendingCmd_ = 0xE4; serial_.write(frame); appendLog("TX STATIC WRITE " + QString(frame.toHex(' ').toUpper()));
}
void MainWindow::storeStaticArea() {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (staticPendingCmd_ || operation_ != Operation::None || versionRequestPending_ || snRequestPending_) { QMessageBox::information(this, "通信忙", "请等待当前通信完成后再保存静态区。"); return; }
    const QByteArray frame = makeFrame(0xE5, {}); staticPendingCmd_ = 0xE5; serial_.write(frame); appendLog("TX STATIC STORE " + QString(frame.toHex(' ').toUpper()));
}

quint16 MainWindow::spadRowValue(int pattern, int row) const {
    quint16 value = 0;
    for (int column = 0; column < 10; ++column)
        if (spadCells_.at((pattern * 100) + (row * 10) + column)->isChecked()) value |= (1u << (9 - column));
    return value;
}

void MainWindow::setSpadRowValue(int pattern, int row, quint16 value, bool mismatch) {
    for (int column = 0; column < 10; ++column) {
        QToolButton *cell = spadCells_.at((pattern * 100) + (row * 10) + column);
        cell->setChecked(value & (1u << (9 - column)));
        cell->setStyleSheet(mismatch ? "background:#FFE5E5; color:#C62828; border:1px solid #E57373; border-radius:5px;" : "");
    }
}

void MainWindow::readSpad() {
    if (!serial_.isOpen() || operation_ != Operation::None) { QMessageBox::warning(this, "无法读取", "请先打开串口并等待当前任务结束。"); return; }
    beginSpadRead(false);
}

void MainWindow::clearCurrentSpadPattern() {
    if (!spadPatternTabs_) return;
    const int pattern = spadPatternTabs_->currentIndex();
    if (pattern < 0) return;
    for (int row = 0; row < 10; ++row) for (int column = 0; column < 10; ++column) {
        QToolButton *cell = spadCells_.at(pattern * 100 + row * 10 + column);
        cell->setChecked(false); cell->setStyleSheet("");
    }
    appendLog(QString("SPAD Pattern %1 已清除（尚未下发，请点击确认并下发全部配置）").arg(pattern));
}

void MainWindow::writeSpad() {
    if (!serial_.isOpen() || operation_ != Operation::None) { QMessageBox::warning(this, "无法写入", "请先打开串口并等待当前任务结束。"); return; }
    spadExpected_.clear(); spadExpected_.reserve(40);
    QVector<Request> requests; requests.append({0x0024, 0x00000001, true, true});
    for (int pattern = 0; pattern < 4; ++pattern) for (int row = 0; row < 10; ++row) {
        const quint16 value = spadRowValue(pattern, row); spadExpected_.append(value);
        requests.append({0x0028, value, true, true}); requests.append({0x0024, (static_cast<quint32>(pattern * 10 + row) << 4) | 0x1u, true, true});
    }
    operation_ = Operation::SpadWrite; queue_ = requests; queueIndex_ = 0; failedCount_ = 0; setBusy(true);
    appendLog("SPAD 写入：按 data → address 顺序下发 4×10 行"); sendNext();
}

void MainWindow::beginSpadRead(bool verify) {
    spadVerify_ = verify; spadReadIndex_ = 0;
    QVector<Request> requests; requests.append({0x0024, 0x00000000, true, true});
    for (int index = 0; index < 40; ++index) { requests.append({0x0024, static_cast<quint32>(index) << 4, true, true}); requests.append({0x0028, 0, false, true}); }
    operation_ = Operation::SpadRead; queue_ = requests; queueIndex_ = 0; failedCount_ = 0; setBusy(true);
    appendLog(QString("SPAD 读取：4×10 行%1").arg(verify ? "，并执行回读校验" : "")); sendNext();
}

void MainWindow::readSpadTsId() {
    if (!serial_.isOpen() || operation_ != Operation::None) { QMessageBox::warning(this, "无法读取", "请先打开串口并等待当前任务结束。"); return; }
    operation_ = Operation::SpadTsId; queue_ = {{0x00A0, 0, false, true}}; queueIndex_ = 0; failedCount_ = 0; setBusy(true); appendLog("读取 upi_ts_id"); sendNext();
}

bool MainWindow::consumeStaticFrame(const QByteArray &frame) {
    if (!staticPendingCmd_) return false;
    const quint8 cmd = static_cast<quint8>(frame[3]); if (cmd != staticPendingCmd_) return false;
    const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]); const QByteArray data = frame.mid(7, length);
    if (cmd == 0xE6 && length == 88) {
        staticAreaEdit_->setPlainText(QString(data.toHex(' ').toUpper()));
        topVersionLabel_->setText(QString("顶板版本：0x%1%2").arg(static_cast<quint8>(data[0]), 2, 16, QLatin1Char('0')).arg(static_cast<quint8>(data[1]), 2, 16, QLatin1Char('0')).toUpper());
        refreshHeatmapDefaultPath();
        appendLog("静态区读取成功，" + topVersionLabel_->text());
    }
    else if (length != 1 || static_cast<quint8>(data[0]) != 0) appendLog("静态区命令失败");
    else appendLog("静态区命令成功");
    staticPendingCmd_ = 0; return true;
}

bool MainWindow::consumeVersionFrame(const QByteArray &frame) {
    const quint16 receivedCrc = (static_cast<quint8>(frame.at(frame.size() - 2)) << 8) | static_cast<quint8>(frame.back());
    if (crc16Modbus(frame.left(frame.size() - 2)) != receivedCrc) {
        versionLabel_->setText("版本：CRC 错误"); versionRequestPending_ = false;
        QTimer::singleShot(100, this, &MainWindow::requestBoardSn);
        return true;
    }
    const quint8 cmd = static_cast<quint8>(frame[3]);
    const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]);
    if (cmd != 0x0A) return false;
    const QByteArray data = frame.mid(7, length);
    versionLabel_->setText(length ? "版本：" + QString::fromLatin1(data) : "版本：设备未返回版本号");
    refreshHeatmapDefaultPath();
    appendLog("GETVERSION " + versionLabel_->text());
    versionRequestPending_ = false;
    QTimer::singleShot(100, this, &MainWindow::requestBoardSn);
    return true;
}

bool MainWindow::consumeSnFrame(const QByteArray &frame) {
    if (frame.size() < 9) return false;
    const quint8 cmd = static_cast<quint8>(frame[3]);
    if (cmd != 0xFC && cmd != 0xFF) return false;
    const quint16 receivedCrc = (static_cast<quint8>(frame.at(frame.size() - 2)) << 8) | static_cast<quint8>(frame.back());
    if (crc16Modbus(frame.left(frame.size() - 2)) != receivedCrc) { snLabel_->setText("SN：CRC 错误"); snRequestPending_ = false; appendLog("GET_SN CRC 错误"); }
    else if (cmd == 0xFF) {
        const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]); const QByteArray data = frame.mid(7, length);
        snLabel_->setText("SN：设备拒绝命令（FF " + QString(data.toHex(' ').toUpper()) + ")");
        appendLog("GET_SN 设备 NACK：CMD=FF，数据=" + QString(data.toHex(' ').toUpper()));
        snRequestPending_ = false;
    } else {
        const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]); const QByteArray data = frame.mid(7, length);
        appendLog("GET_SN 原始数据：" + QString(data.toHex(' ').toUpper()));
        if (data.size() < 2) snLabel_->setText("SN：返回长度错误");
        else {
            // FC 响应数据段前两个字节即 SN，例如 00 02 显示为 0002；其余字节为附带数据。
            const QByteArray sn = data.left(2);
            const QString value = QString(sn.toHex().toUpper());
            snLabel_->setText("SN：" + value); refreshHeatmapDefaultPath(); appendLog("GET_SN " + snLabel_->text());
        }
        snRequestPending_ = false;
    }
    if (autoReadSpadPending_) { autoReadSpadPending_ = false; QTimer::singleShot(0, this, &MainWindow::readSpad); }
    return true;
}

void MainWindow::toggleHistogramStream() {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (histogramStreaming_) {
        if (histogramStopPending_) return;
        const QByteArray close = makeFrame(0x02, {});
        if (serial_.write(close) != close.size()) { appendLog("TX HIST CLOSE 发送失败"); return; }
        histogramStopPending_ = true; histogramStreamButton_->setEnabled(false); histogramStatus_->setText("正在关流..."); appendLog("TX HIST CLOSE " + QString(close.toHex(' ').toUpper()));
        QTimer::singleShot(1000, this, [this] { if (histogramStopPending_) { histogramStopPending_ = false; histogramStreaming_ = false; histogramStreamButton_->setText("读取直方图"); histogramStreamButton_->setEnabled(true); histogramStatus_->setText("关流响应超时"); appendLog("直方图关流响应超时"); } });
        return;
    }
    if (operation_ != Operation::None || versionRequestPending_ || snRequestPending_) { QMessageBox::information(this, "通信忙", "请等待当前通信任务完成后再读取直方图。"); return; }
    histogramBins_.fill(0, 1024); histogramFirstReceived_ = false; histogramSecondReceived_ = false; histogramStopPending_ = false; histogramRxCount_ = 0; histogramView_->setBins({});
    if (histogramPeakLabel_) histogramPeakLabel_->setText("最高峰：(x, y) = (-, -)");
    const QByteArray frame = makeFrame(0x07, {});
    if (serial_.write(frame) != frame.size()) { appendLog("直方图读取命令发送失败"); return; }
    histogramStreaming_ = true; histogramStreamButton_->setText("关流"); histogramStatus_->setText("已发送 0x07，持续解析中...");
    appendLog("TX HIST READ " + QString(frame.toHex(' ').toUpper()));
}

bool MainWindow::consumeHistogramFrame(const QByteArray &frame) {
    const quint16 receivedCrc = (static_cast<quint8>(frame.at(frame.size()-2)) << 8) | static_cast<quint8>(frame.back());
    if (crc16Modbus(frame.left(frame.size()-2)) != receivedCrc) { appendLog("直方图 CRC 错误"); return false; }
    const quint8 cmd = static_cast<quint8>(frame[3]); const quint8 channel = static_cast<quint8>(frame[4]);
    const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]);
    if (cmd == 0x02 && histogramStopPending_ && length == 1) {
        histogramStopPending_ = false; histogramStreaming_ = false; histogramStreamButton_->setText("读取直方图"); histogramStreamButton_->setEnabled(true);
        histogramStatus_->setText(static_cast<quint8>(frame[7]) == 0 ? "已关流" : "关流失败");
        appendLog("直方图关流响应：" + QString(frame.mid(7, length).toHex(' ').toUpper()));
        return true;
    }
    if (cmd != 0x07 || length != 1024) return false;
    if (histogramStopPending_) return true; // 已发送关流，丢弃缓存中的后续直方图帧。
    const QByteArray data = frame.mid(7, length);
    // 每帧为 512 个小端 uint16，按 [256][2] 交错排列；先输出第 0 列 256 个，再输出第 1 列 256 个。
    QVector<quint16> reordered; reordered.reserve(512);
    for (int column = 0; column < 2; ++column) for (int row = 0; row < 256; ++row) {
        const int pos = 2 * row + column;
        const int offset = pos * 2;
        reordered.append(static_cast<quint8>(data[offset]) | (static_cast<quint16>(static_cast<quint8>(data[offset + 1])) << 8));
    }
    const bool second = channel == 0x22 || (channel != 0x12 && histogramFirstReceived_);
    const int base = second ? 512 : 0;
    for (int i = 0; i < 512; ++i) histogramBins_[base + i] = reordered.at(i);
    if (second) histogramSecondReceived_ = true; else histogramFirstReceived_ = true;
    histogramView_->setBins(histogramBins_); // 每帧到达立即刷新；另一半保留上一帧的结果。
    const int peakX = histogramView_->peakIndex();
    if (histogramPeakLabel_ && peakX >= 0)
        histogramPeakLabel_->setText(QString("最高峰：(x, y) = (%1, %2)").arg(peakX).arg(histogramView_->peakValue()));
    histogramStatus_->setText(QString("实时解析：已更新 %1 区（512 bins）").arg(second ? "后半" : "前半"));
    if (histogramRxCount_ == 1 || histogramRxCount_ % 60 == 0)
        appendLog(QString("HIST RX #%1，通道 0x%2，已按 256×2 小端交错格式重排").arg(histogramRxCount_).arg(channel, 2, 16, QLatin1Char('0')).toUpper());
    if (histogramFirstReceived_ && histogramSecondReceived_) {
        histogramStatus_->setText(QString("持续解析中：最新 1024 bins（第 %1 帧）").arg(histogramRxCount_));
        if (histogramRxCount_ % 60 == 0) appendLog("直方图完整刷新：两帧合并为 1024 bins");
        histogramFirstReceived_ = false; histogramSecondReceived_ = false;
    }
    return true;
}

void MainWindow::readOne() {
    quint16 address = 0;
    if (parseHex16(readAddress_, &address, "读取地址", false)) {
        readValueDisplay_->clear();
        start(Operation::ReadOne, {{address, 0, false}});
    }
}

void MainWindow::writeOne() {
    quint16 address = 0; quint32 value = 0;
    if (parseHex16(writeAddress_, &address, "写入地址", false) && parseHex32(writeValue_, &value, "写入值"))
        start(Operation::WriteOne, {{address, value, true}});
}

void MainWindow::readRegister() {
    quint16 address = 0;
    if (parseHex16(registerAddress_, &address, "寄存器地址", false)) {
        registerReadValue_->clear();
        registerStatus_->setText(QString("正在读取寄存器 0x%1…").arg(address, 4, 16, QLatin1Char('0')).toUpper());
        start(Operation::ReadRegister, {{address, 0, false, true}});
    }
}

void MainWindow::writeRegister() {
    quint16 address = 0;
    quint32 value = 0;
    if (parseHex16(registerAddress_, &address, "寄存器地址", false) && parseHex32(registerValue_, &value, "寄存器写入值")) {
        registerStatus_->setText(QString("正在写入寄存器 0x%1…").arg(address, 4, 16, QLatin1Char('0')).toUpper());
        start(Operation::WriteRegister, {{address, value, true, true}});
    }
}

const MainWindow::RegisterField *MainWindow::selectedRegisterField() const {
    if (!registerField_) return nullptr;
    const int index = registerField_->currentData().toInt();
    const QString search = registerField_->currentText().trimmed();
    if (index >= 0 && index < registerFields_.size() && search == registerField_->itemText(registerField_->currentIndex()))
        return &registerFields_.at(index);
    for (const RegisterField &field : registerFields_) {
        if (field.name.compare(search, Qt::CaseInsensitive) == 0)
            return &field;
    }
    return nullptr;
}

void MainWindow::readRegisterField() {
    const RegisterField *field = selectedRegisterField();
    if (!field) { QMessageBox::warning(this, "未选择字段", "请先从寄存器域列表选择一个字段。"); return; }
    const quint16 address = field->address;
    registerAddress_->setText(QString("%1").arg(address, 4, 16, QLatin1Char('0')).toUpper());
    registerStatus_->setText(QString("正在读取域 %1 [bit%2:%3]…").arg(field->name).arg(field->msb).arg(field->lsb));
    appendLog(QString("寄存器域读：%1，地址 %2，bit[%3:%4]").arg(field->name, hex(address, 4)).arg(field->msb).arg(field->lsb));
    start(Operation::ReadRegisterField, {{address, 0, false, true}});
}

void MainWindow::writeRegisterField() {
    const RegisterField *field = selectedRegisterField();
    quint32 value = 0;
    if (!field) { QMessageBox::warning(this, "未选择字段", "请先从寄存器域列表选择一个字段。"); return; }
    if (!field->access.startsWith("RW")) {
        QMessageBox::warning(this, "字段不可直接写", QString("%1 的访问属性为 %2，仅支持 RW/RW_U 域的读改写校验。").arg(field->name, field->access));
        return;
    }
    if (!parseHex32(registerFieldValue_, &value, "域写入值")) return;
    const quint16 address = field->address;
    registerAddress_->setText(QString("%1").arg(address, 4, 16, QLatin1Char('0')).toUpper());
    const int width = field->msb - field->lsb + 1;
    const quint64 limit = width == 32 ? 0x100000000ull : (1ull << width);
    if (value >= limit) {
        QMessageBox::warning(this, "输入错误", QString("%1 是 %2 位字段，域值不能超过 0x%3。").arg(field->name).arg(width).arg(limit - 1, 0, 16).toUpper());
        return;
    }
    pendingFieldValue_ = value;
    registerStatus_->setText(QString("正在读取原寄存器并写入域 %1…").arg(field->name));
    appendLog(QString("寄存器域写：%1=%2，地址 %3，先读改写后回读校验")
              .arg(field->name, hex(value, 0), hex(address, 4)));
    start(Operation::WriteRegisterFieldRead, {{address, 0, false, true}});
}

void MainWindow::readRange() {
    QVector<quint16> addresses;
    if (!makeRange(rangeStart_, rangeEnd_, &addresses)) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, 0, false});
    start(Operation::ReadRange, requests);
}

void MainWindow::writeRange() {
    QVector<quint16> addresses; quint32 value = 0;
    if (!makeRange(rangeStart_, rangeEnd_, &addresses) || !parseHex32(rangeValue_, &value, "批量写入值")) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, value, true});
    start(Operation::WriteRange, requests);
}

void MainWindow::readAll() {
    QVector<quint16> addresses;
    if (!makeAllRange(&addresses)) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, 0, false});
    start(Operation::ReadRange, requests);
}

void MainWindow::writeAll() {
    quint32 value = 0;
    if (!parseHex32(allWriteValue_, &value, "全部写入值")) return;
    QVector<quint16> addresses;
    if (!makeAllRange(&addresses)) return;
    QVector<Request> requests; requests.reserve(addresses.size());
    for (quint16 address : addresses) requests.append({address, value, true});
    start(Operation::WriteRange, requests);
}

void MainWindow::runMbist() {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (operation_ != Operation::None) { QMessageBox::warning(this, "正在运行", "请等待当前操作结束。"); return; }
    const QString sn = mbistSn_->text().trimmed();
    if (sn.isEmpty()) { QMessageBox::warning(this, "缺少 SN", "请先输入当前样品的 SN。 "); return; }
    resultTable_->setRowCount(0);
    failedCount_ = 0;
    currentMbistSn_ = sn;
    currentMbistTimestamp_ = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
    currentMbistFaults_.clear();
    setBusy(true);
    appendLog(QString("开始 MBIST：SN=%1，RAM %2 字节，先写 AAAAAAAA 后写 55555555").arg(sn).arg(ramSizeSpin_->value()));
    startMbistPhase(true);
}

void MainWindow::start(Operation operation, const QVector<Request> &requests) {
    if (!serial_.isOpen()) { QMessageBox::warning(this, "未连接", "请先打开串口。"); return; }
    if (distanceStreaming_ || distanceStopPending_) { QMessageBox::warning(this, "正在开流", "请先关闭实时折线图开流，再执行读写任务。"); return; }
    if (operation_ != Operation::None) { QMessageBox::warning(this, "正在运行", "请等待当前操作结束。"); return; }
    // 寄存器操作在独立页完成，不清空 HIST/MBIST 的结果记录。
    if (operation != Operation::ReadRegister && operation != Operation::WriteRegister)
        resultTable_->setRowCount(0);
    queue_ = requests; queueIndex_ = 0; failedCount_ = 0; operation_ = operation; rxBuffer_.clear();
    setBusy(true);
    appendLog(QString("开始任务，共 %1 项").arg(queue_.size()));
    sendNext();
}

void MainWindow::startMbistPhase(bool writeOnes) {
    QVector<quint16> addresses;
    if (!makeAllRange(&addresses)) { finish("MBIST 启动失败", true); return; }
    queue_.clear();
    queue_.reserve(addresses.size());
    const quint32 value = writeOnes ? 0xAAAAAAAAu : 0x55555555u;
    for (quint16 address : addresses) queue_.append({address, value, true});
    queueIndex_ = 0;
    operation_ = writeOnes ? Operation::MbistWriteOnes : Operation::MbistWriteZeros;
    appendLog(writeOnes ? "MBIST 阶段 1/2：写 AAAAAAAA 并校验" : "MBIST 阶段 2/2：写 55555555 并校验");
    sendNext();
}

void MainWindow::sendNext() {
    if (queueIndex_ >= queue_.size()) {
        if (operation_ == Operation::HeatmapConfigure) { startHeatmapStream(); return; }
        if (operation_ == Operation::SpadWrite) { appendLog("SPAD 写入 ACK 完成，开始完整回读校验"); beginSpadRead(true); return; }
        if (operation_ == Operation::SpadRead) { finish(QString("SPAD 读取完成：%1 行，失败 %2 项").arg(spadReadIndex_).arg(failedCount_), failedCount_ > 0); return; }
        if (operation_ == Operation::SpadTsId) { finish("upi_ts_id 读取完成", failedCount_ > 0); return; }
        if (operation_ == Operation::MbistWriteOnes) { startMbistPhase(false); return; }
        const bool mbist = operation_ == Operation::MbistWriteZeros;
        if (mbist) finalizeMbistRun();
        finish(mbist ? QString("MBIST 完成：异常地址 %1 个；通信/响应失败 %2 项；结果表仅列出实际 bit 异常")
                         .arg(currentMbistFaults_.size()).arg(failedCount_)
                     : QString("任务完成：%1 项，失败 %2 项").arg(queue_.size()).arg(failedCount_), failedCount_ > 0);
        return;
    }
    const Request &request = queue_.at(queueIndex_);
    QByteArray data;
    data.append(char((request.address >> 8) & 0xFF));
    data.append(char(request.address & 0xFF));
    data.append(char(0x04));
    const quint8 cmd = request.write ? kWriteCmd : kReadCmd;
    if (request.write) {
        if (request.littleEndianValue) { // DTS5024G CSR: value[0] is the u32 low byte.
            data.append(char(request.value & 0xFF));
            data.append(char((request.value >> 8) & 0xFF));
            data.append(char((request.value >> 16) & 0xFF));
            data.append(char((request.value >> 24) & 0xFF));
        } else { // HIST RAM legacy display order: high byte first.
            data.append(char((request.value >> 24) & 0xFF));
            data.append(char((request.value >> 16) & 0xFF));
            data.append(char((request.value >> 8) & 0xFF));
            data.append(char(request.value & 0xFF));
        }
    }
    const QByteArray frame = makeFrame(cmd, data);
    appendLog(QString("TX [%1/%2] %3").arg(queueIndex_ + 1).arg(queue_.size()).arg(QString(frame.toHex(' ').toUpper())));
    if (serial_.write(frame) != frame.size()) {
        ++failedCount_; addResult(request.address, request.value, 0, "发送失败"); ++queueIndex_; sendNext(); return;
    }
    timeout_.start(kTimeoutMs);
}

void MainWindow::onReadyRead() {
    rxBuffer_.append(serial_.readAll());
    while (rxBuffer_.size() >= 9) {
        const int start = rxBuffer_.indexOf(char(kHead));
        if (start < 0) { rxBuffer_.clear(); return; }
        if (start > 0) rxBuffer_.remove(0, start);
        if (rxBuffer_.size() < 7) return;
        const int length = (static_cast<quint8>(rxBuffer_.at(5)) << 8) | static_cast<quint8>(rxBuffer_.at(6));
        const int total = 9 + length;
        if (rxBuffer_.size() < total) return;
        const QByteArray frame = rxBuffer_.left(total);
        rxBuffer_.remove(0, total);
        timeout_.stop();
        const bool histogramData = histogramStreaming_ && static_cast<quint8>(frame[3]) == 0x07 && length == 1024;
        if (histogramData) {
            ++histogramRxCount_;
            if (histogramRxCount_ == 1 || histogramRxCount_ % 60 == 0)
                appendLog(QString("RX HIST #%1：1024 字节").arg(histogramRxCount_));
        } else appendLog("RX " + QString(frame.toHex(' ').toUpper()));
        if (staticPendingCmd_ && consumeStaticFrame(frame)) continue;
        if (versionRequestPending_) {
            if (consumeVersionFrame(frame)) continue;
            appendLog("GETVERSION 等待期间收到非版本帧，已忽略");
            continue;
        }
        if (snRequestPending_) {
            if (consumeSnFrame(frame)) continue;
            appendLog("GET_SN 等待期间收到非 SN 帧，已忽略");
            continue;
        }
        if (heatmapStreaming_ || heatmapStopPending_) {
            if (!consumeHeatmapFrame(frame)) appendLog("热力图扫描期间收到非数据帧，已忽略");
            continue;
        }
        if (distanceStreaming_ || distanceStopPending_) {
            if (!consumeDistanceFrame(frame)) appendLog("实时开流期间收到非数据帧，已忽略");
            continue;
        }
        if (histogramStreaming_) { consumeHistogramFrame(frame); continue; }
        if (operation_ == Operation::None || queueIndex_ >= queue_.size()) { appendLog("收到未匹配响应帧，已忽略"); continue; }
        if (!consumeFrame(frame)) { ++failedCount_; ++queueIndex_; sendNext(); }
    }
}

bool MainWindow::consumeFrame(const QByteArray &frame) {
    const Request &request = queue_.at(queueIndex_);
    if (frame.size() < 9 || static_cast<quint8>(frame[1]) != kDeviceId || static_cast<quint8>(frame[2]) != kDeviceType) {
        addResult(request.address, request.value, 0, "响应头错误");
        if (operation_ == Operation::ReadRegister || operation_ == Operation::WriteRegister) registerStatus_->setText("寄存器操作失败：响应头错误");
        return false;
    }
    const quint16 receivedCrc = (static_cast<quint8>(frame.at(frame.size() - 2)) << 8) | static_cast<quint8>(frame.back());
    if (crc16Modbus(frame.left(frame.size() - 2)) != receivedCrc) {
        addResult(request.address, request.value, 0, "CRC 错误");
        if (operation_ == Operation::ReadRegister || operation_ == Operation::WriteRegister) registerStatus_->setText("寄存器操作失败：CRC 错误");
        return false;
    }
    const quint8 cmd = static_cast<quint8>(frame[3]);
    const int length = (static_cast<quint8>(frame[5]) << 8) | static_cast<quint8>(frame[6]);
    const QByteArray data = frame.mid(7, length);
    if (cmd != (request.write ? kWriteCmd : kReadCmd)) {
        addResult(request.address, request.value, 0, "命令码不匹配");
        if (operation_ == Operation::ReadRegister || operation_ == Operation::WriteRegister) registerStatus_->setText("寄存器操作失败：命令码不匹配");
        return false;
    }
    if (request.write) {
        if (data.size() != 1 || static_cast<quint8>(data[0]) != 0x00) {
            addResult(request.address, request.value, 0, "写入失败");
            if (operation_ == Operation::WriteRegister) registerStatus_->setText("寄存器写入失败：设备返回错误");
            return false;
        }
        if (operation_ == Operation::SpadWrite || operation_ == Operation::SpadRead || operation_ == Operation::HeatmapConfigure) {
            ++queueIndex_; sendNext(); return true;
        }
        // Write ACK succeeded; immediately read back the same address before next item.
        queue_[queueIndex_].write = false;
        appendLog("写入 ACK 成功，开始回读校验");
        sendNext();
        return true;
    }
    if (data.size() == 1 && static_cast<quint8>(data[0]) == 0x01) {
        addResult(request.address, 0, 0, "读取失败（设备返回 01）");
        if (operation_ == Operation::ReadRegister || operation_ == Operation::ReadRegisterField || operation_ == Operation::WriteRegisterFieldRead)
            registerStatus_->setText("寄存器读取失败：设备返回 01");
        return false;
    }
    if (data.size() != 7 || static_cast<quint8>(data[2]) != 0x04) { addResult(request.address, 0, 0, "读取响应长度错误"); return false; }
    // READ_REG responses return the address as addr_L, addr_H (little-endian).
    const quint16 returnedAddress = static_cast<quint8>(data[0]) |
                                    (static_cast<quint16>(static_cast<quint8>(data[1])) << 8);
    const quint32 value = request.littleEndianValue
                              ? static_cast<quint32>(static_cast<quint8>(data[3])) |
                                    (static_cast<quint32>(static_cast<quint8>(data[4])) << 8) |
                                    (static_cast<quint32>(static_cast<quint8>(data[5])) << 16) |
                                    (static_cast<quint32>(static_cast<quint8>(data[6])) << 24)
                              : (static_cast<quint32>(static_cast<quint8>(data[3])) << 24) |
                                    (static_cast<quint32>(static_cast<quint8>(data[4])) << 16) |
                                    (static_cast<quint32>(static_cast<quint8>(data[5])) << 8) |
                                    static_cast<quint8>(data[6]);
    if (returnedAddress != request.address) { addResult(request.address, request.value, value, "返回地址不匹配"); return false; }
    if (operation_ == Operation::SpadTsId) {
        const int tsId = static_cast<int>((value >> 24) & 0x3);
        spadTsIdLabel_->setText(QString("当前 upi_ts_id：%1（Pattern %1）").arg(tsId));
        appendLog(QString("upi_ts_id = %1").arg(tsId)); ++queueIndex_; sendNext(); return true;
    }
    if (operation_ == Operation::SpadRead) {
        const int index = spadReadIndex_++; const quint16 rowValue = static_cast<quint16>(value & 0x03FF);
        const int pattern = index / 10, row = index % 10;
        const bool mismatch = spadVerify_ && index < spadExpected_.size() && rowValue != spadExpected_.at(index);
        setSpadRowValue(pattern, row, rowValue, mismatch);
        appendLog(QString("SPAD P%1 row%2 addr=%3 value=0x%4%5").arg(pattern).arg(row).arg(index).arg(rowValue, 3, 16, QLatin1Char('0')).toUpper().arg(mismatch ? " 校验失败" : ""));
        if (mismatch) ++failedCount_;
        ++queueIndex_; sendNext(); return true;
    }
    if (operation_ == Operation::ReadRegisterField) {
        const RegisterField *field = selectedRegisterField();
        if (!field) { addResult(request.address, 0, value, "寄存器域未选择"); return false; }
        const int width = field->msb - field->lsb + 1;
        const quint32 mask = width == 32 ? 0xFFFFFFFFu : static_cast<quint32>((1ull << width) - 1) << field->lsb;
        const quint32 fieldValue = (value & mask) >> field->lsb;
        registerFieldValue_->setText(QString::number(fieldValue, 16).toUpper());
        registerReadValue_->setText(hex(value, 8));
        registerStatus_->setText(QString("域 %1 = 0x%2（寄存器 %3）").arg(field->name).arg(fieldValue, 0, 16).arg(hex(value, 8)).toUpper());
        appendLog(QString("寄存器域读结果：%1 = 0x%2，寄存器原值 %3").arg(field->name).arg(fieldValue, 0, 16).arg(hex(value, 8)).toUpper());
        addResult(request.address, 0, value, QString("域 %1 = 0x%2").arg(field->name).arg(fieldValue, 0, 16).toUpper());
        ++queueIndex_; sendNext();
        return true;
    }
    if (operation_ == Operation::WriteRegisterFieldRead) {
        const RegisterField *field = selectedRegisterField();
        if (!field) { addResult(request.address, 0, value, "寄存器域未选择"); return false; }
        const int width = field->msb - field->lsb + 1;
        const quint32 mask = width == 32 ? 0xFFFFFFFFu : static_cast<quint32>((1ull << width) - 1) << field->lsb;
        const quint32 updatedValue = (value & ~mask) | ((pendingFieldValue_ << field->lsb) & mask);
        queue_[queueIndex_].value = updatedValue;
        queue_[queueIndex_].write = true;
        operation_ = Operation::WriteRegisterFieldWrite;
        appendLog(QString("寄存器域读改写：原值 %1，写入整寄存器 %2").arg(hex(value, 8), hex(updatedValue, 8)));
        sendNext();
        return true;
    }
    const bool mbistOnes = operation_ == Operation::MbistWriteOnes;
    const bool mbistZeros = operation_ == Operation::MbistWriteZeros;
    const bool fieldWrite = operation_ == Operation::WriteRegisterFieldWrite;
    const bool verify = operation_ == Operation::WriteOne || operation_ == Operation::WriteRange ||
                        operation_ == Operation::WriteRegister || fieldWrite || mbistOnes || mbistZeros;
    bool ok = !verify || value == request.value;
    if (fieldWrite) {
        const RegisterField *field = selectedRegisterField();
        if (!field) { addResult(request.address, request.value, value, "寄存器域未选择"); return false; }
        const int width = field->msb - field->lsb + 1;
        const quint32 mask = width == 32 ? 0xFFFFFFFFu : static_cast<quint32>((1ull << width) - 1) << field->lsb;
        ok = (value & mask) == ((pendingFieldValue_ << field->lsb) & mask);
        registerFieldValue_->setText(QString::number((value & mask) >> field->lsb, 16).toUpper());
        registerReadValue_->setText(hex(value, 8));
        registerStatus_->setText(ok ? QString("域 %1 写入并回读校验成功").arg(field->name)
                                    : QString("域 %1 写入校验失败").arg(field->name));
        appendLog(QString("寄存器域校验：%1，期望 0x%2，实际 0x%3，%4")
                  .arg(field->name).arg(pendingFieldValue_, 0, 16)
                  .arg((value & mask) >> field->lsb, 0, 16).arg(ok ? "成功" : "失败").toUpper());
    }
    if (operation_ == Operation::ReadOne && ok)
        readValueDisplay_->setText(hex(value, 8));
    if (operation_ == Operation::ReadRegister && ok) {
        registerReadValue_->setText(hex(value, 8));
        registerStatus_->setText(QString("寄存器读取成功：%1").arg(hex(value, 8)));
    }
    if (operation_ == Operation::WriteRegister)
        registerStatus_->setText(ok ? "寄存器写入并回读校验成功" : "寄存器写入校验失败");
    if (mbistOnes || mbistZeros) {
        if (!ok) {
            const quint32 stuckZeroMask = request.value & ~value;
            const quint32 stuckOneMask = ~request.value & value;
            MbistFault &fault = currentMbistFaults_[request.address];
            fault.address = request.address;
            fault.stuckAtZero |= stuckZeroMask;
            fault.stuckAtOne |= stuckOneMask;
            if (mbistOnes) {
                fault.writeOneReceived = value;
                fault.hasWriteOneReceived = true;
            } else {
                fault.writeZeroReceived = value;
                fault.hasWriteZeroReceived = true;
            }
            appendLog(QString("MBIST 发现异常：地址 %1，阶段 %2")
                      .arg(hex(request.address, 4), mbistOnes ? "写AA校验" : "写55校验"));
        }
    } else {
        const QString prefix = (operation_ == Operation::ReadRegister || operation_ == Operation::WriteRegister || fieldWrite) ? "寄存器" : "";
        addResult(request.address, verify ? request.value : 0, value,
                  ok ? (verify ? prefix + "写入校验成功" : prefix + "读取成功") : prefix + "写入校验失败");
    }
    if (!ok) ++failedCount_;
    ++queueIndex_; sendNext();
    return true;
}

void MainWindow::onTimeout() {
    if (operation_ == Operation::None || queueIndex_ >= queue_.size()) return;
    const Request &request = queue_.at(queueIndex_);
    appendLog("等待响应超时");
    if (operation_ == Operation::ReadRegister || operation_ == Operation::WriteRegister) registerStatus_->setText("寄存器操作超时");
    ++failedCount_; addResult(request.address, request.value, 0, "超时"); ++queueIndex_; sendNext();
}

void MainWindow::addResult(quint16 address, quint32 expected, quint32 actual, const QString &state) {
    const int row = resultTable_->rowCount(); resultTable_->insertRow(row);
    const bool isWriteVerification = operation_ == Operation::WriteOne || operation_ == Operation::WriteRange || operation_ == Operation::WriteRegister;
    const bool isMbistSummary = state.startsWith("MBIST");
    const QStringList texts = {hex(address, 4), isMbistSummary ? "AA→55" : (isWriteVerification ? hex(expected, 8) : "-"),
                               isMbistSummary ? "-" : hex(actual, 8), state};
    const bool failure = state.contains("失败") || state.contains("错误") || state.contains("超时") || state.startsWith("MBIST 异常：");
    for (int col = 0; col < texts.size(); ++col) {
        auto *item = new QTableWidgetItem(texts.at(col));
        if (failure) {
            item->setBackground(QColor("#FFE5E5"));
            item->setForeground(QColor("#A61B1B"));
        }
        resultTable_->setItem(row, col, item);
    }
}

void MainWindow::finish(const QString &message, bool failed) {
    const Operation completed = operation_;
    timeout_.stop(); operation_ = Operation::None; setBusy(false);
    status_->setText(failed ? "任务完成（有失败）" : "任务完成"); appendLog(message);
    if (completed == Operation::SpadRead && autoReadStaticPending_) {
        autoReadStaticPending_ = false;
        QTimer::singleShot(100, this, &MainWindow::readStaticArea);
    }
}

void MainWindow::setBusy(bool busy) {
    readButton_->setEnabled(!busy); writeButton_->setEnabled(!busy);
    rangeReadButton_->setEnabled(!busy); rangeWriteButton_->setEnabled(!busy);
    readAllButton_->setEnabled(!busy); writeAllButton_->setEnabled(!busy);
    mbistButton_->setEnabled(!busy);
    registerReadButton_->setEnabled(!busy); registerWriteButton_->setEnabled(!busy);
    registerFieldReadButton_->setEnabled(!busy); registerFieldWriteButton_->setEnabled(!busy);
    if (spadReadButton_) spadReadButton_->setEnabled(!busy);
    if (spadWriteButton_) spadWriteButton_->setEnabled(!busy);
    if (spadClearButton_) spadClearButton_->setEnabled(!busy);
    if (spadTsIdButton_) spadTsIdButton_->setEnabled(!busy);
    if (staticReadButton_) staticReadButton_->setEnabled(!busy);
    if (staticWriteButton_) staticWriteButton_->setEnabled(!busy);
    if (staticStoreButton_) staticStoreButton_->setEnabled(!busy);
}

void MainWindow::finalizeMbistRun() {
    QVector<quint16> addresses;
    makeAllRange(&addresses);
    for (quint16 address : addresses) {
        if (!currentMbistFaults_.contains(address)) { addResult(address, 0, 0, "MBIST 通过"); continue; }
        const MbistFault &fault = currentMbistFaults_.value(address);
        QStringList descriptions;
        if (fault.stuckAtZero) {
            descriptions.append(QString("0:%1 RAA:%2")
                                .arg(bitNumbers(fault.stuckAtZero), hex(fault.writeOneReceived, 8)));
        }
        if (fault.stuckAtOne) {
            descriptions.append(QString("1:%1 R55:%2")
                                .arg(bitNumbers(fault.stuckAtOne), hex(fault.writeZeroReceived, 8)));
        }
        addResult(fault.address, 0, 0, "MBIST 异常：" + descriptions.join("；"));
        mbistRecords_.append({currentMbistSn_, currentMbistTimestamp_, fault.address, fault.stuckAtZero, fault.stuckAtOne,
                              fault.writeOneReceived, fault.writeZeroReceived, fault.hasWriteOneReceived, fault.hasWriteZeroReceived});
    }
    mbistRuns_.append({currentMbistSn_, currentMbistTimestamp_, ramSizeSpin_->value(), static_cast<int>(currentMbistFaults_.size())});
    appendLog(QString("MBIST 已归档：SN=%1，异常地址 %2 个，累计检测 %3 个 SN")
              .arg(currentMbistSn_).arg(currentMbistFaults_.size()).arg(mbistRuns_.size()));
}

void MainWindow::exportMbistXlsx() {
    if (mbistRuns_.isEmpty()) {
        QMessageBox::information(this, "暂无数据", "请至少完成一次 MBIST 检测后再导出。 ");
        return;
    }
    const QString fileName = QFileDialog::getSaveFileName(this, "导出 MBIST Excel", dataFilePath("MBIST", "xlsx"), "Excel files (*.xlsx)");
    if (fileName.isEmpty()) return;

    QXlsx::Document workbook;
    workbook.renameSheet("Sheet1", "检测汇总");
    const QStringList summaryHeaders = {"SN", "检测时间", "RAM 大小(字节)", "异常地址数量", "结论"};
    for (int column = 0; column < summaryHeaders.size(); ++column) workbook.write(1, column + 1, summaryHeaders.at(column));
    int row = 2;
    for (const MbistRun &run : mbistRuns_) {
        workbook.write(row, 1, run.sn);
        workbook.write(row, 2, run.timestamp);
        workbook.write(row, 3, run.ramSize);
        workbook.write(row, 4, run.faultCount);
        workbook.write(row, 5, run.faultCount == 0 ? "PASS" : "FAIL");
        ++row;
    }
    workbook.addSheet("异常明细");
    workbook.selectSheet("异常明细");
    const QStringList faultHeaders = {"SN", "检测时间", "地址", "常0 bit", "写1接收", "常1 bit", "写0接收", "结论"};
    for (int column = 0; column < faultHeaders.size(); ++column) workbook.write(1, column + 1, faultHeaders.at(column));
    row = 2;
    for (const MbistRecord &record : mbistRecords_) {
        workbook.write(row, 1, record.sn);
        workbook.write(row, 2, record.timestamp);
        workbook.write(row, 3, hex(record.address, 4));
        workbook.write(row, 4, record.stuckAtZero ? bitNumbers(record.stuckAtZero) : "-");
        workbook.write(row, 5, record.hasWriteOneReceived ? hex(record.writeOneReceived, 8) : "-");
        workbook.write(row, 6, record.stuckAtOne ? bitNumbers(record.stuckAtOne) : "-");
        workbook.write(row, 7, record.hasWriteZeroReceived ? hex(record.writeZeroReceived, 8) : "-");
        workbook.write(row, 8, "FAIL");
        ++row;
    }
    if (!workbook.saveAs(fileName)) {
        QMessageBox::critical(this, "导出失败", "无法创建 Excel 文件。 ");
        return;
    }
    appendLog(QString("MBIST Excel 已导出：%1；包含 %2 个 SN、%3 条异常记录")
              .arg(fileName).arg(mbistRuns_.size()).arg(mbistRecords_.size()));
}

void MainWindow::exportResults() {
    const QString fileName = QFileDialog::getSaveFileName(this, "导出结果", dataFilePath("HistRAM", "txt"), "Text files (*.txt)");
    if (fileName.isEmpty()) return;
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) { QMessageBox::critical(this, "导出失败", file.errorString()); return; }
    QTextStream out(&file);
    out << "Address\tExpected\tActual\tResult\n";
    for (int row = 0; row < resultTable_->rowCount(); ++row) {
        for (int col = 0; col < resultTable_->columnCount(); ++col) {
            if (col) out << '\t';
            out << resultTable_->item(row, col)->text();
        }
        out << '\n';
    }
    appendLog("结果已导出：" + fileName);
}
