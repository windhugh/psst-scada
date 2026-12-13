#pragma once

#include <QObject>
#include <QHash>
#include <QJsonObject>
#include <QList>

class QTcpServer;
class QTcpSocket;
class SimulationService;

// 极简 IEC 61850 MMS 服务端（ISO-on-TCP，默认端口 102）
// 支持：TPKT/COTP 建链、MMS Initiate / Read / Write / GetNameList / Conclude
// 不支持：报告（BRCB/URCB）、SCL 模型导入、文件服务、GOOSE/SV
class Iec61850Server : public QObject
{
    Q_OBJECT
public:
    explicit Iec61850Server(SimulationService *sim, QObject *parent = nullptr);

    bool start(const QString &host, quint16 port, const QJsonObject &options);
    void stop();
    bool isRunning() const;
    quint16 port() const { return m_port; }
    QString domain() const { return m_domain; }
    int pointCount() const { return m_points.size(); }

private:
    struct ModelPoint
    {
        QString ref;      // 61850 对象引用，如 GGIO1$ST$Ind1$stVal
        QString type;     // boolean / float / int
        QString source;   // HR:索引 / CO:索引
        int index = 0;
        double scale = 1.0;
        bool writable = false;
    };

    void loadModel(const QJsonObject &options);
    void onNewConnection();
    void onReadyRead(QTcpSocket *socket);
    void handleCotp(QTcpSocket *socket, const QByteArray &cotp);
    void handleMms(QTcpSocket *socket, const QByteArray &mms);
    QByteArray readValue(const ModelPoint &point) const;
    bool writeValue(const ModelPoint &point, const QByteArray &data);
    const ModelPoint *findModel(const QString &domain, const QString &item) const;

    SimulationService *m_sim = nullptr;
    QTcpServer *m_server = nullptr;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QList<ModelPoint> m_points;
    QString m_domain = QStringLiteral("TEMPLATE");
    quint16 m_port = 0;
};
