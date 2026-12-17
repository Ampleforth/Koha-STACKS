#include "releaseupdates.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QVersionNumber>

namespace {

const auto releaseEndpoint = "https://api.github.com/repos/Ampleforth/TagMagic/releases/latest";
const auto releasePage = "https://github.com/Ampleforth/TagMagic/releases/tag/";

}

ReleaseUpdates::ReleaseUpdates(const QUrl &endpoint, QObject *parent)
    : QObject(parent), m_endpoint(endpoint.isEmpty() ? QUrl(releaseEndpoint) : endpoint) {}

QString ReleaseUpdates::version() const {
    return QStringLiteral(TAGMAGIC_VERSION);
}

void ReleaseUpdates::check() {
    if (m_checking)
        return;
    m_checking = true;
    m_status = tr("Checking for updates…");
    emit changed();

    QNetworkRequest request(m_endpoint);
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setRawHeader("User-Agent", "TagMagic/" + version().toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(8000);
    auto *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        finish(reply);
        reply->deleteLater();
    });
}

void ReleaseUpdates::finish(QNetworkReply *reply) {
    const auto httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (httpStatus == 404) {
        m_status = tr("No public release was found on GitHub.");
    } else if (reply->error() != QNetworkReply::NoError || httpStatus != 200) {
        m_status = tr("Could not check for updates. Try again later.");
    } else {
        const auto release = QJsonDocument::fromJson(reply->readAll()).object();
        const auto tag = release.value("tag_name").toString();
        static const QRegularExpression versionTag(R"(\Av?([0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9})\z)");
        const auto match = versionTag.match(tag);
        if (release.value("draft").toBool() || release.value("prerelease").toBool()) {
            m_status = tr("No public release was found on GitHub.");
        } else if (!match.hasMatch()) {
            m_status = tr("GitHub returned an unrecognized release version.");
        } else {
            const auto latest = match.captured(1);
            const bool newer = QVersionNumber::fromString(latest) > QVersionNumber::fromString(version());
            m_latestVersion = newer ? latest : QString{};
            m_releaseUrl = newer ? QUrl(QString::fromLatin1(releasePage) + tag) : QUrl{};
            m_status = newer ? tr("Tag Magic %1 is available.").arg(latest) : tr("Tag Magic is up to date.");
        }
    }
    m_checking = false;
    emit changed();
}
