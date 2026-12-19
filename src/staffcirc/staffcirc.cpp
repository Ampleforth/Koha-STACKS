#include "staffcirc.h"

#include <QSet>

namespace {

// The plugin asks about four times a second while its page is showing.
constexpr qint64 FreshMs = 3000;
// An item lifted off is forgotten (its state, and whether it's hidden from
// Koha) after this long; a tag missed by one read comes back sooner.
constexpr qint64 GraceMs = 2000;
// Koha's answer counts as "not checked out" (or "still checked out") from the
// third question on, about ten seconds after the request: a checkout waiting
// for the librarian to confirm takes a while. Later answers can still change it.
constexpr int SettleAfter = 3;

QString demoSite() { return QStringLiteral("https://koha-staff.example.org"); }

} // namespace

StaffCirc::StaffCirc(bool demo, QObject *parent) : QObject(parent), m_demo(demo) {
    connect(&m_service, &StaffService::contacted, this, &StaffCirc::contacted);
    connect(&m_service, &StaffService::refused, this, &StaffCirc::refused);
    connect(&m_service, &StaffService::securityRequested, this,
            [this](int id, const QString &barcode, bool secure, const QString &origin) {
        // The plugin checks the item in or out whatever the answer: only the
        // list of items (empty while the toggle is open) keeps Koha away.
        if (m_manual)
            return m_service.finishSecurity(id, false, tr("The Manual security toggle is open in STACKS."));
        if (m_held.contains(barcode))
            return m_service.finishSecurity(id, false,
                                            tr("Item %1 stays hidden from Koha until it's lifted off the reader.").arg(barcode));
        m_requests.insert(id, Request{origin, barcode, secure ? QStringLiteral("checkin") : QStringLiteral("checkout")});
        emit securityRequested(id, barcode, secure);
    });
    connect(&m_koha, &KohaClient::itemsFound, this, [this](const QString &barcode, const QList<inventory::Item> &items) {
        bool out = false;
        for (const inventory::Item &item : items)
            out = out || !item.dueDate.isEmpty();
        kohaAnswered(barcode, !items.isEmpty(), out, {});
    });
    connect(&m_koha, &KohaClient::failed, this, [this](const QString &message) {
        kohaAnswered(m_checking, false, false, message);
    });
    // "connected" turns into "waiting" once Koha stops asking, and lifted
    // items are forgotten.
    m_tick.setInterval(1000);
    QString shown;
    connect(&m_tick, &QTimer::timeout, this, [this, shown]() mutable {
        if (const QString state = kohaState(); state != shown) {
            shown = state;
            emit kohaChanged();
        }
        forgetLifted();
    });
}

void StaffCirc::configure(const QVariantMap &settings) {
    m_kohaSettingsSite = StaffService::originOf(QUrl(settings.value("kohaUrl").toString().trimmed()));
    QStringList allowed;
    for (const QString &site : settings.value("staffCircSites").toStringList()) {
        const QString origin = StaffService::originOf(QUrl(site.trimmed()));
        if (!origin.isEmpty() && !allowed.contains(origin))
            allowed.append(origin);
    }
    m_allowed = allowed;
    const KohaClient::Config config{settings.value("kohaUrl").toString(), settings.value("kohaClientId").toString(),
                                    settings.value("kohaClientSecret").toString()};
    const KohaClient::Config previous = m_koha.config();
    if (previous.baseUrl != config.baseUrl || previous.clientId != config.clientId
        || previous.clientSecret != config.clientSecret) {
        m_koha.cancel();
        m_koha.setConfig(config);
        // Ask again, of the Koha now set up.
        if (!m_checking.isEmpty())
            m_checkQueue.prepend(std::exchange(m_checking, QString()));
        askKoha();
    }
    updateService();
    emit kohaChanged();
}

int StaffCirc::port() const {
    // Tests use a free port; Koha's plugin only looks at 4039.
    const int port = qEnvironmentVariableIntValue("STACKS_STAFFCIRC_PORT");
    return port > 0 && port < 65536 ? port : StaffService::DefaultPort;
}

QStringList StaffCirc::sites() const {
    QStringList sites;
    if (!m_kohaSettingsSite.isEmpty())
        sites.append(m_kohaSettingsSite);
    for (const QString &site : m_allowed)
        if (!sites.contains(site))
            sites.append(site);
    return sites;
}

void StaffCirc::updateService() {
    m_service.setAllowedOrigins(sites());
    if (sites().contains(m_asking))
        m_asking.clear();
}

QString StaffCirc::kohaState() const {
    if (!m_open)
        return QStringLiteral("closed");
    if (!m_problem.isEmpty())
        return QStringLiteral("off");
    const bool fresh = m_lastContact > 0 && QDateTime::currentMSecsSinceEpoch() - m_lastContact < FreshMs;
    return m_demo || fresh ? QStringLiteral("connected") : QStringLiteral("waiting");
}

void StaffCirc::open() {
    if (m_open)
        return;
    m_open = true;
    m_problem.clear();
    QString error;
    if (!m_service.listen(port(), &error))
        m_problem = tr("Port %1 on this computer is taken (%2). Another RFID staff program, such as MK Solutions' "
                       "StaffStation, may be running: close it, then open Staff Circ again.")
                        .arg(port())
                        .arg(error);
    if (m_demo) {
        m_kohaSite = demoSite();
        m_lastContact = QDateTime::currentMSecsSinceEpoch();
    }
    m_tick.start();
    emit kohaChanged();
}

void StaffCirc::close() {
    if (!m_open)
        return;
    m_open = false;
    m_service.close();
    m_tick.stop();
    m_asking.clear();
    m_requests.clear();
    m_lastContact = 0;
    m_koha.cancel();
    m_checking.clear();
    m_checkQueue.clear();
    m_checks.clear();
    m_last.clear();
    m_held.clear();
    m_lastSeen.clear();
    ++m_generation;
    m_tags.clear();
    if (std::exchange(m_manual, false))
        emit manualChanged();
    rebuild();
    report({});
    emit kohaChanged();
}

QSet<QString> StaffCirc::onReader() const {
    QSet<QString> ids;
    for (const QVariant &value : m_tags)
        if (const QString id = value.toMap().value("itemId").toString(); !id.isEmpty())
            ids.insert(id);
    return ids;
}

void StaffCirc::setPad(const QVariantList &tags) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QSet<QString> before = onReader();
    m_tags = tags;
    const QSet<QString> after = onReader();
    // For an item just lifted: the last moment it was known to be there.
    for (const QString &id : before | after)
        m_lastSeen.insert(id, now);
    if (m_manual)
        m_held.unite(after);
    rebuild();
}

void StaffCirc::forgetLifted() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QSet<QString> here = onReader();
    for (auto it = m_lastSeen.begin(); it != m_lastSeen.end();) {
        if (here.contains(it.key()) || now - it.value() < GraceMs) {
            ++it;
            continue;
        }
        m_held.remove(it.key());
        m_last.remove(it.key());
        it = m_lastSeen.erase(it);
    }
    // Koha is still asked about an item lifted off; the answer is reported,
    // and then forgotten.
    for (auto it = m_checks.begin(); it != m_checks.end();)
        it = it->done && !m_lastSeen.contains(it.key()) ? m_checks.erase(it) : std::next(it);
}

void StaffCirc::rebuild() {
    QVariantList items;
    QHash<QString, qsizetype> index;
    for (const QVariant &value : std::as_const(m_tags)) {
        const QVariantMap tag = value.toMap();
        const QString itemId = tag.value("itemId").toString();
        const QString afi = tag.value("afi").toString();
        const bool secured = tag.value("secured").toBool();
        if (!itemId.isEmpty()) {
            if (const auto it = index.constFind(itemId); it != index.cend()) {
                QVariantMap entry = items.at(*it).toMap();
                entry.insert("tags", entry.value("tags").toInt() + 1);
                entry.insert("uids", entry.value("uids").toStringList() << tag.value("uid").toString());
                entry.insert("secured", entry.value("secured").toBool() && secured);
                entry.insert("anySecured", entry.value("anySecured").toBool() || secured);
                if (QStringList afis = entry.value("afi").toString().split(QStringLiteral(", "), Qt::SkipEmptyParts);
                    !afi.isEmpty() && !afis.contains(afi))
                    entry.insert("afi", (afis << afi).join(QStringLiteral(", ")));
                // The tag that needs a look shows: a failed rewrite, then a rewrite.
                const QString outcome = tag.value("outcome").toString();
                const QString shown = entry.value("outcome").toString();
                if ((outcome == u"unconverted" && shown != u"unconverted") || (outcome == u"converted" && shown == u"read")) {
                    for (const char *key : {"outcome", "message", "formatName", "fromName"})
                        entry.insert(key, tag.value(key));
                }
                items[*it] = entry;
                continue;
            }
            index.insert(itemId, items.size());
        }
        items.append(QVariantMap{{"itemId", itemId},
                                 {"uids", QStringList{tag.value("uid").toString()}},
                                 {"tags", 1},
                                 {"formatName", tag.value("formatName")},
                                 {"fromName", tag.value("fromName")},
                                 {"outcome", tag.value("outcome")},
                                 {"message", tag.value("message")},
                                 {"afi", afi},
                                 {"secured", secured},
                                 {"anySecured", secured}});
    }
    QList<StaffService::Item> served;
    for (QVariant &value : items) {
        QVariantMap entry = value.toMap();
        const QString itemId = entry.value("itemId").toString();
        entry.insert("mixed", entry.value("anySecured").toBool() && !entry.value("secured").toBool());
        entry.remove("anySecured");
        if (!itemId.isEmpty()) {
            const bool held = m_held.contains(itemId);
            entry.insert("held", held);
            if (const QVariantMap last = m_last.value(itemId); !last.isEmpty()) {
                entry.insert("action", last.value("action"));
                entry.insert("actionOutcome", last.value("outcome"));
                entry.insert("actionMessage", last.value("message"));
            }
            if (const auto check = m_checks.constFind(itemId); check != m_checks.cend()) {
                entry.insert("koha", check->state);
                entry.insert("kohaText", kohaText(*check));
                entry.insert("kohaMessage", check->message);
            }
            if (!m_manual && !held)
                served.append({itemId, entry.value("secured").toBool()});
        }
        value = entry;
    }
    m_service.setItems(served);
    if (items == m_items)
        return;
    m_items = items;
    emit itemsChanged();
}

void StaffCirc::setManual(bool manual) {
    if (manual == m_manual || (manual && !m_open))
        return;
    m_manual = manual;
    if (manual)
        m_held.unite(onReader());
    rebuild();
    emit manualChanged();
    if (manual)
        report(tr("Koha can't see the reader while the Manual security toggle is open."));
    else if (!onReader().isEmpty())
        report(tr("The items on the reader stay hidden from Koha until they're lifted off."));
    else
        report({});
}

void StaffCirc::contacted(const QString &origin) {
    const QString before = kohaState();
    const bool moved = origin != m_kohaSite;
    m_kohaSite = origin;
    m_lastContact = QDateTime::currentMSecsSinceEpoch();
    if (moved || kohaState() != before)
        emit kohaChanged();
}

void StaffCirc::refused(const QString &origin) {
    if (m_refused.contains(origin) || m_asking == origin)
        return;
    m_asking = origin;
    emit kohaChanged();
}

void StaffCirc::allowSite() {
    if (m_asking.isEmpty())
        return;
    if (!m_allowed.contains(m_asking))
        m_allowed.append(m_asking);
    m_asking.clear();
    updateService();
    emit sitesChanged(m_allowed);
    emit kohaChanged();
}

void StaffCirc::refuseSite() {
    if (m_asking.isEmpty())
        return;
    m_refused.append(m_asking);
    m_asking.clear();
    emit kohaChanged();
}

void StaffCirc::forgetSites() {
    m_allowed.clear();
    updateService();
    emit sitesChanged(m_allowed);
    emit kohaChanged();
}

void StaffCirc::handleTag(const QVariantMap &result) {
    const QString outcome = result.value("outcome").toString();
    if (outcome == u"converted") {
        report(tr("Item %1 was rewritten as ISO 28560-2.").arg(result.value("itemId").toString()));
    } else if (outcome == u"unconverted" || outcome == u"failed") {
        report(result.value("message").toString());
        // A rewrite that failed leaves the item usable; the Backend plays a notice.
        if (outcome == u"failed")
            emit alert(true);
    }
}

void StaffCirc::securitySet(const QVariantMap &result) {
    const int id = result.value("id").toInt();
    const Request request = m_requests.take(id);
    const QString outcome = result.value("outcome").toString();
    const QString message = result.value("message").toString();
    const bool ok = outcome != u"failed";
    if (id > 0)
        m_service.finishSecurity(id, ok, message);
    const QString itemId = result.value("itemId").toString();
    if (!m_open || request.action.isEmpty() || itemId.isEmpty())
        return;
    m_last.insert(itemId, {{"action", request.action}, {"outcome", outcome}, {"message", message}});
    if (request.action == u"manual") {
        m_checks.remove(itemId);
        m_checkQueue.removeAll(itemId);
    } else {
        startCheck(itemId, request.action, request.simulated);
    }
    if (!ok) {
        report(message);
        emit alert(true);
    } else {
        report((result.value("secure").toBool() ? tr("Item %1: security on. %2") : tr("Item %1: security off. %2"))
                   .arg(itemId, message));
    }
    rebuild();
}

void StaffCirc::setSecurity(const QString &itemId, bool secure) {
    if (!m_open || itemId.isEmpty())
        return;
    const int id = --m_localId;
    m_requests.insert(id, Request{{}, itemId, QStringLiteral("manual")});
    emit securityRequested(id, itemId, secure);
}

void StaffCirc::setAllSecurity(bool secure) {
    for (const QVariant &value : std::as_const(m_items)) {
        const QVariantMap item = value.toMap();
        const bool secured = item.value("secured").toBool();
        if (secure ? !secured : secured || item.value("mixed").toBool())
            setSecurity(item.value("itemId").toString(), secure);
    }
}

void StaffCirc::simulateKoha(bool secure) {
    if (!m_open)
        return;
    contacted(demoSite());
    if (m_manual)
        return report(tr("Koha can't see the reader while the Manual security toggle is open."));
    // What the plugin would see: the items that aren't hidden from Koha.
    for (const QVariant &value : std::as_const(m_items)) {
        const QVariantMap item = value.toMap();
        const QString itemId = item.value("itemId").toString();
        if (itemId.isEmpty() || item.value("held").toBool())
            continue;
        const int id = --m_localId;
        m_requests.insert(id, Request{demoSite(), itemId, secure ? QStringLiteral("checkin") : QStringLiteral("checkout"), true});
        emit securityRequested(id, itemId, secure);
    }
}

void StaffCirc::startCheck(const QString &itemId, const QString &action, bool simulated) {
    Check check;
    check.action = action;
    check.generation = ++m_generation;
    check.simulated = simulated;
    m_checkQueue.removeAll(itemId);
    if (!simulated && !m_koha.configured()) {
        check.state = QStringLiteral("unchecked");
        check.done = true;
        m_checks.insert(itemId, check);
        return;
    }
    check.state = QStringLiteral("checking");
    m_checks.insert(itemId, check);
    scheduleCheck(itemId);
}

void StaffCirc::scheduleCheck(const QString &itemId) {
    const Check &check = m_checks[itemId];
    const int delay = m_checkDelays.isEmpty() ? 0 : m_checkDelays.value(qMin(check.asked, int(m_checkDelays.size()) - 1));
    QTimer::singleShot(delay, this, [this, itemId, generation = check.generation] {
        const auto it = m_checks.find(itemId);
        if (it == m_checks.end() || it->generation != generation || it->done)
            return;
        // The simulated Koha did what it was asked.
        if (it->simulated) {
            it->state = it->action == u"checkout" ? QStringLiteral("out") : QStringLiteral("in");
            it->done = true;
            return rebuild();
        }
        if (!m_checkQueue.contains(itemId))
            m_checkQueue.append(itemId);
        askKoha();
    });
}

void StaffCirc::askKoha() {
    // One question at a time: the client runs one request after another.
    while (m_checking.isEmpty() && !m_checkQueue.isEmpty()) {
        const QString itemId = m_checkQueue.takeFirst();
        const auto it = m_checks.constFind(itemId);
        if (it == m_checks.cend() || it->done)
            continue;
        m_checking = itemId;
        m_checkingGeneration = it->generation;
        m_koha.lookupBarcode(itemId);
    }
}

void StaffCirc::kohaAnswered(const QString &barcode, bool found, bool out, const QString &error) {
    if (barcode.isEmpty() || barcode != m_checking)
        return;
    m_checking.clear();
    const auto it = m_checks.find(barcode);
    if (it != m_checks.end() && it->generation == m_checkingGeneration && !it->done) {
        Check &check = *it;
        ++check.asked;
        const bool checkout = check.action == u"checkout";
        if (!error.isEmpty()) {
            check.state = QStringLiteral("error");
            check.message = error;
            check.done = true;
            report(tr("Couldn't ask Koha about item %1: %2").arg(barcode, error));
        } else if (!found) {
            check.state = QStringLiteral("unknown");
            check.done = true;
            report(tr("Koha has no item with barcode %1.").arg(barcode));
            emit alert(true);
        } else if (out == checkout) {
            check.state = out ? QStringLiteral("out") : QStringLiteral("in");
            check.message.clear();
            check.done = true;
            report(out ? tr("Koha checked out item %1.").arg(barcode) : tr("Koha checked in item %1.").arg(barcode));
        } else {
            // Asked again while the item is on the reader, in case the
            // librarian is still confirming the checkout.
            const bool more = check.asked < m_checkDelays.size() && m_lastSeen.contains(barcode);
            if ((check.asked >= SettleAfter || !more) && check.state == u"checking") {
                check.state = checkout ? QStringLiteral("notOut") : QStringLiteral("stillOut");
                report(checkout ? tr("Koha hasn't checked out item %1, and its security is off.").arg(barcode)
                                : tr("Koha hasn't checked in item %1.").arg(barcode));
                emit alert(checkout);
            }
            if (more)
                scheduleCheck(barcode);
            else
                check.done = true;
        }
        rebuild();
    }
    askKoha();
}

QString StaffCirc::kohaText(const Check &check) {
    const QString state = check.state;
    if (state == u"checking")
        return tr("Checking Koha…");
    if (state == u"out")
        return tr("Checked out");
    if (state == u"in")
        return tr("Checked in");
    if (state == u"notOut")
        return tr("Not checked out");
    if (state == u"stillOut")
        return tr("Still checked out");
    if (state == u"unknown")
        return tr("Not in Koha");
    if (state == u"error")
        return tr("Koha didn't answer");
    return check.action == u"checkout" ? tr("Sent to Check out") : tr("Sent to Check in");
}

void StaffCirc::report(const QString &message) {
    if (message == m_status)
        return;
    m_status = message;
    emit statusChanged();
}
