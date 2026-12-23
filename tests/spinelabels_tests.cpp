// Spine Labels, from Chiroprinter's own tests: looking items up over SIP2 and
// Koha's REST API, templates and branches, sharing them, and printing.
#include <QDir>
#include <QApplication>
#include <QFontDatabase>
#include <QImage>
#include <cmath>
#include <QPrintDialog>
#include <QPrinter>
#include <QTcpServer>
#include <QTcpSocket>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtMath>
#include <QtTest>

#include "appearance.h"
#include "credentials.h"
#include "kohasession.h"
#include "spinelabels.h"
#include "windowsprint.h"

namespace {

// In memory, so no test touches the real store; available = false stands for
// one that can't be reached.
class MemoryCredentials final : public CredentialStore {
public:
    std::optional<QString> read(const QString &service, const QString &account) override {
        if (!available || !passwords.contains(service + u'/' + account))
            return std::nullopt;
        return passwords.value(service + u'/' + account);
    }

    bool write(const QString &service, const QString &account, const QString &password) override {
        if (available)
            passwords.insert(service + u'/' + account, password);
        return available;
    }

    bool remove(const QString &service, const QString &account) override {
        if (available)
            passwords.remove(service + u'/' + account);
        return available;
    }

    QMap<QString, QString> passwords;
    bool available = true;
};


bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}


// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QVariantMap themeNamed(const QString &id) {
    for (const auto &entry : appThemes())
        if (entry.toMap().value("id") == id)
            return entry.toMap();
    return {};
}

} // namespace

class SpineLabelTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        static MemoryCredentials fallback;
        setSystemCredentialsForTests(&fallback);
    }

    // The SIP password is only in the store, and only for the server and user
    // it was saved for.
    void sipPasswordStaysWithItsServer() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        SpineLabels labels(dir.filePath("libraries.json"), nullptr, &credentials);
        QVariantMap sip{{"host", "127.0.0.1"}, {"port", 6001}, {"institution", "MAIN"}, {"username", "test-user"}};
        QVERIFY(!labels.saveSipSettings(sip)); // the first save needs it
        sip.insert("password", "pw-one");
        QVERIFY(labels.saveSipSettings(sip));
        QCOMPARE(credentials.passwords.size(), 1);
        QVERIFY(credentials.passwords.firstKey().startsWith("SIP/"));
        {
            QFile file(dir.filePath("libraries.json"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(!file.readAll().contains("pw-one"));
        } // closed again before the next save: Windows can't replace an open file
        sip.insert("password", "");
        QVERIFY(labels.saveSipSettings(sip)); // an empty field keeps it
        sip.insert("username", "other-user");
        QVERIFY(!labels.saveSipSettings(sip)); // not for another user
        QVERIFY(labels.status().contains("only sent"));
        sip.insert("password", "pw-two");
        QVERIFY(labels.saveSipSettings(sip));
        QCOMPARE(credentials.passwords.size(), 1); // the old one is gone
        QCOMPARE(credentials.passwords.first(), QString("pw-two"));
        credentials.available = false;
        sip.insert("password", "pw-three");
        QVERIFY(!labels.saveSipSettings(sip));
        QVERIFY(labels.status().contains("nothing was saved"));
        credentials.available = true;
        QVERIFY(labels.forgetSipPassword());
        QVERIFY(credentials.passwords.isEmpty());
    }

    void looksUpKohaItem() {
        QTemporaryDir dir;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MemoryCredentials credentials;
        SpineLabels backend(dir.filePath("libraries.json"), nullptr, &credentials);
        QVERIFY(backend.saveBranch({{"name", "Main"}}));
        QVERIFY(backend.saveBranch({{"name", "East"}}));
        QVERIFY(backend.saveSipSettings({{"host", "127.0.0.1"}, {"port", server.serverPort()},
                                         {"institution", "MAIN"}, {"username", "test-user"}, {"password", "test-password"}}));
        QVERIFY(backend.saveSource("sip")); // Koha's API is the default
        SpineLabels active(dir.filePath("libraries.json"), nullptr, &credentials);
        auto run = [&](const QString &barcode, const QByteArray &reply) {
            active.lookup(barcode);
            QTRY_VERIFY(active.busy());
            QTRY_VERIFY(server.hasPendingConnections());
            auto *socket = server.nextPendingConnection();
            QTRY_VERIFY(socket->bytesAvailable() >= 33);
            QCOMPARE(socket->readAll(), QByteArray("9300CNtest-user|COtest-password|\r"));
            socket->write("941\r");
            QTRY_VERIFY(socket->bytesAvailable() >= 32);
            const auto request = socket->readAll();
            QVERIFY(request.startsWith("17"));
            QVERIFY(request.endsWith("AOMAIN|AB" + barcode.toUtf8() + "|AC|\r"));
            socket->write(reply.left(21));
            QTRY_COMPARE(socket->bytesToWrite(), 0);
            QVERIFY(active.busy());
            socket->write(reply.mid(21));
            QTRY_VERIFY(!active.busy());
            socket->deleteLater();
        };
        run("000123", "1803010120261210    120000AB123|AJLe caf\xc3\xa9|AQMAIN|CRADULT|ZC641.5 ADA|\r");
        QCOMPARE(active.item().value("AB").toString(), QString("123"));
        QCOMPARE(active.item().value("AJ").toString(), QString::fromUtf8("Le caf\xc3\xa9"));
        QCOMPARE(active.item().value("ZC").toString(), QString("641.5 ADA"));
        run("000124", "1801010120261210    120000AB000124|AJ|\r");
        QVERIFY(active.item().isEmpty());
        QCOMPARE(active.status(), QString("Koha could not find this barcode."));
    }

    void looksUpApiItemAndMarcFields() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        const auto path = dir.filePath("libraries.json");
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const auto url = QString("http://127.0.0.1:%1/").arg(server.serverPort());
        SpineLabels setup(path, nullptr, &credentials);
        QVERIFY(setup.saveBranch({{"name", "Main"}}));
        KohaSession session;
        SpineLabels backend(path, nullptr, &credentials);
        backend.setSession(&session);
        backend.lookup("001+2");
        QVERIFY(backend.status().contains("Set up Koha"));
        session.setBaseUrl(url);
        QVERIFY(backend.kohaConfigured());
        backend.lookup("001+2");
        QCOMPARE(backend.status(), QString("Sign in to Koha first."));
        const auto branchId = backend.branches().first().toMap().value("id").toString();
        auto respond = [&](const QByteArray &start, const QByteArray &required, const QByteArray &body, const QByteArray &type,
                           const QByteArray &status = "200 OK") {
            QTRY_VERIFY(server.hasPendingConnections());
            auto *socket = server.nextPendingConnection();
            QByteArray request;
            QTRY_VERIFY(([&] {
                request += socket->readAll();
                return request.contains(required);
            })());
            QVERIFY2(request.startsWith(start), request);
            socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Type: " + type
                          + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        };
        session.signIn("ada", "pass&word");
        respond("GET /cgi-bin/koha/mainpage.pl ", "User-Agent: STACKS/",
                "<form id=\"loginform\"><input type=\"text\" name=\"login_userid\"><input type=\"password\" name=\"login_password\"></form>",
                "text/html");
        respond("POST /cgi-bin/koha/mainpage.pl ", "login_userid=ada&login_password=pass%26word", "<html></html>",
                "text/html\r\nSet-Cookie: CGISESSID=staff-1; path=/; HttpOnly");
        respond("GET /api/v1/libraries?", "CGISESSID=staff-1", "[]", "application/json");
        QTRY_VERIFY(backend.kohaSignedIn());
        backend.lookup("001+2");
        respond("GET /api/v1/items?external_id=001%2B2&_match=exact", "CGISESSID=staff-1",
                "[{\"external_id\":\"001+2\",\"biblio_id\":17,\"callnumber\":\"641.5 ADA\",\"location\":\"NONFICTION\",\n"
                "                    \"collection_code\":\"BOOK\",\"effective_item_type_id\":\"BK\",\"copy_number\":\"2\",\n"
                "                    \"biblio\":{\"title\":\"The kitchen guide\"}}]", "application/json");
        respond("GET /api/v1/biblios/17 ", "application/marcxml+xml", "\n"
                "          <record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                "            <datafield tag=\"100\"><subfield code=\"a\">Adams, Beatrice</subfield></datafield>\n"
                "            <datafield tag=\"245\"><subfield code=\"a\">The kitchen guide /</subfield></datafield>\n"
                "            <datafield tag=\"264\" ind2=\"1\"><subfield code=\"c\">[2022]</subfield></datafield>\n"
                "            <datafield tag=\"490\"><subfield code=\"a\">Cookery guides ;</subfield><subfield code=\"v\">3</subfield></datafield>\n"
                "            <datafield tag=\"526\"><subfield code=\"a\">Reading Counts</subfield><subfield code=\"c\">9.3</subfield></datafield>\n"
                "            <datafield tag=\"526\"><subfield code=\"a\">Accelerated Reader AR</subfield><subfield code=\"c\">4.2</subfield><subfield code=\"d\">1</subfield></datafield>\n"
                "            <datafield tag=\"600\"><subfield code=\"a\">Cook, James,</subfield></datafield>\n"
                "          </record>", "application/marcxml+xml");
        QTRY_VERIFY(!backend.busy());
        const auto item = backend.item();
        QCOMPARE(item.value("LOCATION").toString(), QString("NONFICTION"));
        QCOMPARE(item.value("TYPE").toString(), QString("BK"));
        QCOMPARE(item.value("AUTHOR").toString(), QString("Adams, Beatrice"));
        QCOMPARE(item.value("AUTHOR.cutter").toString(), QString("ADA"));
        QCOMPARE(item.value("AUTHOR.initial").toString(), QString("B"));
        QCOMPARE(item.value("TITLE.first").toString(), QString("kitchen"));
        QCOMPARE(item.value("SERIES.volume").toString(), QString("3"));
        QCOMPARE(item.value("SUBJECT.cutter").toString(), QString("COO"));
        QCOMPARE(item.value("AR.level").toString(), QString("4.2"));
        QCOMPARE(item.value("AR.points").toString(), QString("1"));
        QCOMPARE(item.value("YEAR").toString(), QString("2022"));
        QCOMPARE(item.value("ITEM.copy_number").toString(), QString("2"));
        auto label = backend.newTemplate();
        label.insert("name", "AR example");
        label.insert("lines", QVariantList{QVariantMap{{"code", "AR.level"}, {"points", 10}, {"prefix", "AR "}}});
        QVERIFY(backend.saveTemplate(branchId, label));
        QCOMPARE(backend.resolve(label, item).first().toMap().value("text").toString(), QString("AR 4.2"));
        label.insert("lines", QVariantList{QVariantMap{{"code", "AR.level"}, {"points", 10},
                                                        {"prefix", " AR"}, {"suffix", true}}});
        QCOMPARE(backend.resolve(label, item).first().toMap().value("text").toString(), QString("4.2 AR"));
        label.insert("lines", QVariantList{
            QVariantMap{{"code", "AJ"}, {"trimMode", "beforeFirst"}, {"trimDelimiter", " "}, {"prefix", "A: "}},
            QVariantMap{{"code", "AJ"}, {"trimMode", "afterLast"}, {"trimDelimiter", " "}, {"uppercase", true}},
            QVariantMap{{"code", "CS"}, {"trimMode", "lastChars"}, {"trimCount", 3}}});
        const auto trimmed = backend.resolve(label, item);
        QCOMPARE(trimmed[0].toMap().value("text").toString(), QString("A: The"));
        QCOMPARE(trimmed[1].toMap().value("text").toString(), QString("GUIDE"));
        QCOMPARE(trimmed[2].toMap().value("text").toString(), QString("ADA"));
        label.insert("lines", QVariantList{
            QVariantMap{{"code", "AJ"}, {"trimMode", "beforeNth"}, {"trimDelimiter", " "}, {"trimOccurrence", 2}},
            QVariantMap{{"code", "AJ"}, {"trimMode", "afterNth"}, {"trimDelimiter", " "}, {"trimOccurrence", 2}},
            QVariantMap{{"code", "AJ"}, {"trimMode", "afterNth"}, {"trimDelimiter", " "}, {"trimOccurrence", 4}}});
        const auto byOccurrence = backend.resolve(label, item);
        QCOMPARE(byOccurrence[0].toMap().value("text").toString(), QString("The kitchen"));
        QCOMPARE(byOccurrence[1].toMap().value("text").toString(), QString("guide"));
        QCOMPARE(byOccurrence[2].toMap().value("text").toString(), QString("The kitchen guide"));

        backend.lookup("unknown");
        respond("GET /api/v1/items?external_id=unknown", "CGISESSID=staff-1", "[]", "application/json");
        QTRY_VERIFY(!backend.busy());
        QVERIFY(backend.item().isEmpty());
        // Koha ended the session.
        backend.lookup("001+2");
        respond("GET /api/v1/items?external_id=001%2B2", "CGISESSID=staff-1", "{\"error\":\"Session has been expired.\"}",
                "application/json", "401 Unauthorized");
        QTRY_VERIFY(!backend.busy());
        QVERIFY(backend.status().contains("Sign in again"));
        QVERIFY(!backend.kohaSignedIn());

        const auto rule = QVariantMap{{"matchCode", "LOCATION"}, {"matchValue", "STACKS"}};
        QCOMPARE(backend.matchingTemplates({rule}, {{"LOCATION", "stacks"}}).size(), 1);
        QVERIFY(backend.matchingTemplates({rule}, {{"LOCATION", "DISPLAY"}}).isEmpty());
    }

    void sharesBranchesWithoutWorkstationSettings() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        SpineLabels source(dir.filePath("source.json"), nullptr, &credentials);
        QVERIFY(source.saveSipSettings({{"host", "127.0.0.1"}, {"port", 6001}, {"institution", "MAIN"},
                                        {"username", "source-user"}, {"password", "source-password"}}));
        QVERIFY(source.savePrintSettings(2, 1.5, {}));
        QVERIFY(source.saveBranch({{"name", "North"}}));
        const auto sourceId = source.branches().first().toMap().value("id").toString();
        auto label = source.newTemplate();
        label.insert("name", "Fiction");
        auto sourceLines = label.value("lines").toList();
        sourceLines.append(QVariantMap{{"code", "YEAR"}, {"points", 8}, {"sameLine", true}});
        label.insert("lines", sourceLines);
        QVERIFY(source.saveTemplate(sourceId, label));
        const auto exportUrl = QUrl::fromLocalFile(dir.filePath("shared.json"));
        QVERIFY(source.saveBranch({{"name", "South"}}));
        const auto omittedId = source.branches().last().toMap().value("id").toString();
        label.insert("name", "South-only template");
        QVERIFY(source.saveTemplate(omittedId, label));
        QVERIFY(!source.exportBranchConfig(exportUrl, {}));
        QVERIFY(!QFile::exists(exportUrl.toLocalFile()));
        QVERIFY(source.exportBranchConfig(exportUrl, {sourceId}));
        QFile file(exportUrl.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto exported = file.readAll();
        file.close();
        QVERIFY(!exported.contains("source-secret"));
        QVERIFY(!exported.contains("source-client"));
        QVERIFY(!exported.contains("127.0.0.1"));
        QVERIFY(!exported.contains("printing"));
        QVERIFY(!exported.contains("South"));

        SpineLabels destination(dir.filePath("destination.json"), nullptr, &credentials);
        QVERIFY(destination.saveBranch({{"name", "NORTH"}}));
        QVERIFY(destination.savePrintSettings(1, 1, {}));
        const auto targetId = destination.branches().first().toMap().value("id").toString();
        auto local = destination.newTemplate();
        local.insert("name", "Fiction");
        QVERIFY(destination.saveTemplate(targetId, local));
        const auto initial = destination.branches();
        const auto localId = initial.first().toMap().value("templates").toList().first().toMap().value("id");
        const auto review = destination.reviewBranchImport(exportUrl).value("rows").toList();
        QCOMPARE(review.size(), 1);
        QVERIFY(review.first().toMap().value("duplicate").toBool());
        QVERIFY(review.first().toMap().value("canOverwrite").toBool());
        QCOMPARE(review.first().toMap().value("defaultAction").toString(), QString("overwrite"));
        QCOMPARE(review.first().toMap().value("comparison").toMap().value("width").toDouble(), 25.4);
        QCOMPARE(review.first().toMap().value("incoming").toMap().value("width").toDouble(), 50.8);
        QCOMPARE(destination.branches(), initial);
        destination.cancelBranchImport();
        QVERIFY(!destination.applyBranchImport({QVariantMap{{"action", "overwrite"}}}));
        QCOMPARE(destination.branches(), initial);

        QVERIFY(!destination.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "skip"}}}));
        QCOMPARE(destination.branches(), initial);

        QVERIFY(!destination.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(!destination.applyBranchImport({QVariantMap{{"action", "rename"}, {"name", "  fiction "}}}));
        QCOMPARE(destination.branches(), initial);
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "rename"}, {"name", "Imported fiction"}}}));
        QCOMPARE(destination.branches().size(), 1);
        const auto templates = destination.branches().first().toMap().value("templates").toList();
        QCOMPARE(templates.size(), 2);
        QCOMPARE(templates.at(0).toMap().value("width").toDouble(), 25.4);
        QCOMPARE(templates.at(1).toMap().value("width").toDouble(), 50.8);
        QCOMPARE(templates.at(1).toMap().value("name").toString(), QString("Imported fiction"));

        QVERIFY(!destination.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "overwrite"}}}));
        const auto updated = destination.branches().first().toMap().value("templates").toList();
        QCOMPARE(updated.size(), 2);
        QCOMPARE(updated.at(0).toMap().value("width").toDouble(), 50.8);
        QCOMPARE(updated.at(0).toMap().value("id"), localId);
        QVERIFY(updated.at(0).toMap().value("lines").toList().at(1).toMap().value("sameLine").toBool());
        QVERIFY(destination.reviewBranchImport(exportUrl).isEmpty());
        QCOMPARE(destination.status(), QString("No changes to import."));
        QCOMPARE(destination.branches().first().toMap().value("templates").toList(), updated);

        SpineLabels empty(dir.filePath("new.json"), nullptr, &credentials);
        const auto newRows = empty.reviewBranchImport(exportUrl).value("rows").toList();
        QCOMPARE(newRows.size(), 1);
        QVERIFY(!newRows.first().toMap().value("duplicate").toBool());
        QCOMPARE(newRows.first().toMap().value("defaultAction").toString(), QString("import"));
        QVERIFY(empty.applyBranchImport({QVariantMap{{"action", "skip"}}}));
        QVERIFY(empty.branches().isEmpty());
        QVERIFY(!empty.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(empty.applyBranchImport({QVariantMap{{"action", "import"}}}));
        QCOMPARE(empty.branches().size(), 1);
        QVERIFY(destination.sipSettings().isEmpty());
        QCOMPARE(destination.printSettings().value("widthInches").toDouble(), 1.0);
        const auto invalid = dir.filePath("invalid.json");
        QVERIFY(write(invalid, "{\"format\":\"chiroprinter-branches\",\"version\":1,\"branches\":[{\"name\":\"Invalid\"}]}"));
        const auto before = destination.branches();
        QVERIFY(destination.reviewBranchImport(QUrl::fromLocalFile(invalid)).isEmpty());
        QCOMPARE(destination.branches(), before);
    }

    void matchesMultipleRulesAndSharesMode() {
        QTemporaryDir dir;
        SpineLabels source(dir.filePath("source.json"));
        QVERIFY(source.saveBranch({{"name", "MAIN"}}));
        const auto branchId = source.branches().first().toMap().value("id").toString();
        auto label = source.newTemplate();
        label.insert("name", "Multiple rules");
        label.insert("matchRules", QVariantList{QVariantMap{{"code", "LOCATION"}, {"value", "NB"}},
                                                QVariantMap{{"code", "TYPE"}, {"value", "BOOK"}}});
        QCOMPARE(source.matchingTemplates({label}, {{"LOCATION", "nb"}, {"TYPE", "DVD"}}).size(), 1);
        QCOMPARE(source.matchingTemplates({label}, {{"LOCATION", "FIC"}, {"TYPE", "BOOK"}}).size(), 1);
        QVERIFY(source.matchingTemplates({label}, {{"LOCATION", "FIC"}, {"TYPE", "DVD"}}).isEmpty());
        label.insert("matchMode", "and");
        QVERIFY(source.matchingTemplates({label}, {{"LOCATION", "NB"}, {"TYPE", "DVD"}}).isEmpty());
        QCOMPARE(source.matchingTemplates({label}, {{"LOCATION", "nb"}, {"TYPE", "book"}}).size(), 1);
        QVERIFY(source.saveTemplate(branchId, label));

        const auto url = QUrl::fromLocalFile(dir.filePath("export.json"));
        QVERIFY(source.exportBranchConfig(url, {branchId}));
        QFile file(url.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).object().value("version").toInt(), 2);
        SpineLabels destination(dir.filePath("destination.json"));
        QVERIFY(!destination.reviewBranchImport(url).isEmpty());
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "import"}}}));
        const auto copy = destination.branches().first().toMap().value("templates").toList().first().toMap();
        QCOMPARE(copy.value("matchRules"), label.value("matchRules"));
        QCOMPARE(copy.value("matchMode").toString(), QString("and"));
    }

    void savesDefaultLabelStock() {
        QTemporaryDir dir;
        const auto path = dir.filePath("settings.json");
        SpineLabels backend(path);
        QCOMPARE(backend.newTemplate().value("width").toDouble(), 31.75);
        QCOMPARE(backend.newTemplate().value("height").toDouble(), 25.4);
        QVERIFY(backend.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(!backend.printSettings().value("showWindowsPrintDialog").toBool());
        QVERIFY(!backend.savePrintSettings(0, 1, {}));
        QVERIFY(backend.savePrintSettings(2, 1.5, {}, "mm"));
        SpineLabels reopened(path);
        QCOMPARE(reopened.newTemplate().value("width").toDouble(), 50.8);
        QCOMPARE(reopened.printSettings().value("heightInches").toDouble(), 1.5);
        QCOMPARE(reopened.printSettings().value("unit").toString(), QString("mm"));
        QCOMPARE(reopened.source(), QString("koha"));
        QVERIFY(!reopened.saveSource("missing"));
        QVERIFY(reopened.saveSource("sip"));
        SpineLabels themed(path);
        QCOMPARE(themed.source(), QString("sip"));
        QCOMPARE(themed.printSettings().value("unit").toString(), QString("mm"));
        QVERIFY(!themed.printSettings().value("showWindowsPrintDialog").toBool());
        QVERIFY(themed.savePrintSettings(2, 1.5, {}, "mm", true, true));
        QVERIFY(themed.savePrintSettings(2, 1.5, {}, "in", false));
        SpineLabels withDialog(path);
        QVERIFY(!withDialog.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(withDialog.printSettings().value("showWindowsPrintDialog").toBool());

        const auto legacyPath = dir.filePath("legacy.json");
        QVERIFY(write(legacyPath, R"({"printing":{"widthInches":1.25,"heightInches":1}})"));
        SpineLabels legacy(legacyPath);
        QVERIFY(legacy.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(!legacy.printSettings().value("showWindowsPrintDialog").toBool());
    }

    void clonesAndFiltersTemplates() {
        QTemporaryDir dir;
        const auto path = dir.filePath("libraries.json");
        MemoryCredentials credentials;
        SpineLabels backend(path, nullptr, &credentials);
        QVERIFY(backend.saveSipSettings({{"host", "127.0.0.1"}, {"port", 6001}, {"institution", "MAIN"},
                                         {"username", "test-user"}, {"password", "test-password"}}));
        QVERIFY(backend.saveBranch({{"name", "Main"}}));
        QVERIFY(backend.saveBranch({{"name", "East"}}));
        const auto first = backend.branches()[0].toMap().value("id").toString();
        const auto second = backend.branches()[1].toMap().value("id").toString();
        auto label = backend.newTemplate();
        label.insert("name", "Adult fiction");
        label.insert("matchCode", "CR");
        label.insert("matchValue", "FIC");
        QVERIFY(backend.saveTemplate(first, label));
        const auto originals = backend.branches()[0].toMap().value("templates").toList();
        QVERIFY(backend.cloneTemplate(second, originals.first().toMap()));
        SpineLabels restored(path);
        const auto copies = restored.branches()[1].toMap().value("templates").toList();
        auto copy = copies.first().toMap();
        QCOMPARE(copy.value("lines"), originals.first().toMap().value("lines"));
        QVERIFY(copy.value("id") != originals.first().toMap().value("id"));
        QCOMPARE(restored.matchingTemplates(copies, {{"CR", "fic"}}).size(), 1);
        QVERIFY(restored.matchingTemplates(copies, {{"CR", "NF"}}).isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("test-password"));
        file.close();
        copy.insert("name", "East fiction");
        QVERIFY(restored.saveTemplate(second, copy));
        QCOMPARE(restored.branches()[0].toMap().value("templates").toList(), originals);
        QVERIFY(restored.removeBranch(first));
        SpineLabels afterDeletion(path);
        QCOMPARE(afterDeletion.branches().size(), 1);
        const auto survivingBranch = afterDeletion.branches().first().toMap();
        QCOMPARE(survivingBranch.value("id").toString(), second);
        QCOMPARE(survivingBranch.value("templates").toList().first().toMap().value("name").toString(),
                 QString("East fiction"));
        QCOMPARE(afterDeletion.sipSettings(), restored.sipSettings());
    }

    void skipsAndSharesTitleWords() {
        QTemporaryDir dir;
        const auto path = dir.filePath("source.json");
        SpineLabels source(path);
        const auto renderWord = [](const SpineLabels &backend, const QString &title) {
            const QVariantMap label{{"lines", QVariantList{QVariantMap{{"code", "TITLE.first"}}}}};
            return backend.resolve(label, {{"AJ", title}}).first().toMap().value("text").toString();
        };
        QCOMPARE(renderWord(source, "“THE, A, An, of Spider-Man”"), QString("Spider-Man"));
        QCOMPARE(renderWord(source, "Of An And"), QString());
        QCOMPARE(renderWord(source, "An—Unexpected Journey"), QString("Unexpected"));
        QCOMPARE(renderWord(source, "It"), QString("It"));
        QVERIFY(source.saveSkippedTitleWords("THE, Adventures\n the"));
        QCOMPARE(source.skippedTitleWords(), (QStringList{"the", "adventures"}));
        QCOMPARE(renderWord(source, "The Adventures of a Cartographer"), QString("of"));
        QCOMPARE(renderWord(source, "A River"), QString("A"));
        SpineLabels reopened(path);
        QCOMPARE(reopened.skippedTitleWords(), source.skippedTitleWords());
        QCOMPARE(renderWord(reopened, "The Adventures of a Cartographer"), QString("of"));
        const QVariantMap rule{{"matchCode", "TITLE.first"}, {"matchValue", "of"}};
        QCOMPARE(reopened.matchingTemplates({rule}, {{"AJ", "The Adventures of a Cartographer"}}).size(), 1);
        QVERIFY(source.saveBranch({{"name", "MAIN"}}));
        const auto branchId = source.branches().first().toMap().value("id").toString();
        const auto url = QUrl::fromLocalFile(dir.filePath("shared.json"));
        QVERIFY(source.exportBranchConfig(url, {branchId}));

        SpineLabels destination(dir.filePath("destination.json"));
        const auto defaults = destination.skippedTitleWords();
        auto review = destination.reviewBranchImport(url);
        QCOMPARE(review.value("skippedTitleWords").toStringList(), source.skippedTitleWords());
        QVERIFY(destination.applyBranchImport({}, false));
        QCOMPARE(destination.branches().size(), 1);
        QCOMPARE(destination.skippedTitleWords(), defaults);

        review = destination.reviewBranchImport(url);
        QVERIFY(review.value("rows").toList().isEmpty());
        QVERIFY(destination.applyBranchImport({}, true));
        QCOMPARE(destination.skippedTitleWords(), source.skippedTitleWords());
        QVERIFY(destination.reviewBranchImport(url).isEmpty());

        const auto legacyPath = dir.filePath("legacy.json");
        QVERIFY(write(legacyPath, R"({"format":"chiroprinter-branches","version":1,"branches":[{"name":"EAST","templates":[]}]})"));
        review = destination.reviewBranchImport(QUrl::fromLocalFile(legacyPath));
        QVERIFY(!review.isEmpty());
        QVERIFY(!review.contains("skippedTitleWords"));
        QVERIFY(destination.applyBranchImport({}, true));
        QCOMPARE(destination.skippedTitleWords(), source.skippedTitleWords());
        QVERIFY(destination.saveSkippedTitleWords(""));
        SpineLabels emptyList(dir.filePath("destination.json"));
        QVERIFY(emptyList.skippedTitleWords().isEmpty());
        QCOMPARE(renderWord(emptyList, "The River"), QString("The"));
    }

#ifdef Q_OS_WIN

    void directWindowsPrintRequiresAvailablePrinter() {
        const QList<QList<QRectF>> pages{{QRectF(4, 4, 5, 2)}};
        const auto result = WindowsPrint::printLabels({}, "Test labels", QSizeF(31.75, 25.4), 0, pages, false);
        QVERIFY(result.status == WindowsPrint::Status::StartError);
    }

    void windowsPrintPlacesMarksAtLabelOffsets() {
        const auto device = CreateCompatibleDC(nullptr);
        QVERIFY(device);
        const auto deleteDevice = qScopeGuard([&] { DeleteDC(device); });
        const auto bitmap = CreateBitmap(128, 128, 1, 1, nullptr);
        QVERIFY(bitmap);
        const auto deleteBitmap = qScopeGuard([&] { DeleteObject(bitmap); });
        const auto previous = SelectObject(device, bitmap);
        QVERIFY(previous);
        const auto deselectBitmap = qScopeGuard([&] { SelectObject(device, previous); });
        QVERIFY(PatBlt(device, 0, 0, 128, 128, WHITENESS));

        const double dotsPerMm = 203.0 / 25.4;
        const double left = 25.4 / 8;
        const double top = 25.4 * 3 / 32;
        const QList<QRectF> marks{{left, top, 5, 2}, {left, top + 5, 5, 2}};
        QVERIFY(WindowsPrint::drawLabelMarks(device, marks, {dotsPerMm, dotsPerMm}, {}));
        const int x = qRound(203.0 / 8);
        const int y = qRound(203.0 * 3 / 32);
        QCOMPARE(GetPixel(device, x - 1, y), RGB(255, 255, 255));
        QCOMPARE(GetPixel(device, x, y - 1), RGB(255, 255, 255));
        QCOMPARE(GetPixel(device, x, y), RGB(0, 0, 0));
        QCOMPARE(GetPixel(device, x - 1, y + 40), RGB(255, 255, 255));
        QCOMPARE(GetPixel(device, x, y + 40), RGB(0, 0, 0));
    }
#endif

    void resolvesAndPrintsReviewedLabel() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        SpineLabels backend(dir.filePath("libraries.json"), nullptr, &credentials);
        backend.setPreviewTheme(themeNamed("dracula"));
        QVERIFY(backend.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(backend.savePrintSettings(1.25, 1, {}, "in", false));
        auto label = backend.newTemplate();
        auto lines = backend.resolve(label, {{"CS", "641.5 ADA"}});
        QCOMPARE(lines.at(0).toMap().value("text").toString(), QString("641.5\nADA"));
        const auto preview = [&](const QVariantMap &stock, const QVariantList &text) {
            return backend.preview(stock, text, false);
        };
        auto shortStock = label;
        shortStock.insert("height", 15.0);
        const auto shortPreview = preview(shortStock, lines);
        QVERIFY(shortPreview.value("fits").toBool());
        const auto previewImage = [](const QVariantMap &result) {
            const auto imageUrl = result.value("image").toString().toLatin1();
            return QImage::fromData(QByteArray::fromBase64(imageUrl.mid(imageUrl.indexOf(',') + 1)));
        };
        const auto image = previewImage(shortPreview);
        QVERIFY(!image.isNull());
        const auto inkOrigin = [](const QImage &picture) {
            QPoint origin(picture.width(), picture.height());
            for (int y = 0; y < picture.height(); ++y) {
                for (int x = 0; x < picture.width(); ++x) {
                    if (qGray(picture.pixel(x, y)) < 128) {
                        origin.setX(qMin(origin.x(), x));
                        origin.setY(qMin(origin.y(), y));
                    }
                }
            }
            return origin;
        };
        const auto appOrigin = inkOrigin(image);
        const auto driverImage = previewImage(backend.preview(shortStock, lines, false, true));
        QCOMPARE(driverImage.size(), image.size());
        const auto driverOrigin = inkOrigin(driverImage);
        const int sideInset = qCeil(image.width() * (25.4 / 8) / label.value("width").toDouble());
        const int topInset = qCeil(image.height() * (25.4 / 16) / shortStock.value("height").toDouble());
        QVERIFY(appOrigin.x() < image.width() && appOrigin.y() < image.height());
        int feedOffset = 0;
        int leftOffset = 0;
#ifdef Q_OS_WIN
        feedOffset = qRound(12 * 25.4 * 3 / 32);
        leftOffset = qRound(12 * 25.4 / 8);
        QVERIFY(driverOrigin.y() >= feedOffset);
        QVERIFY(driverOrigin.x() >= leftOffset);
#endif
        QCOMPARE(appOrigin - driverOrigin, QPoint(qMax(sideInset, leftOffset) - leftOffset, topInset));

        auto wrapped = lines.at(0).toMap();
        wrapped.insert("text", "WWWWWW WWWWWW");
        auto explicitBreak = wrapped;
        explicitBreak.insert("text", "WWWWWW\nWWWWWW");
        const auto wrappedPreview = preview(label, {wrapped});
        QVERIFY(wrappedPreview.value("fits").toBool());
        QCOMPARE(wrappedPreview.value("image"), preview(label, {explicitBreak}).value("image"));
        auto compact = lines.at(0).toMap();
        const QString fiveLines = "A\ny\nÁ\nA\ny";
        compact.insert("text", fiveLines);
        QImage referenceSize(381, 400, QImage::Format_RGB32);
        QPainter reference(&referenceSize);
        QFont font(compact.value("font").toString());
        font.setPixelSize(qRound(compact.value("points").toDouble() * 25.4 / 72 * 12));
        reference.setFont(font);
        const int previousHeight = reference.boundingRect(QRect(39, 0, 303, 400),
            Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, fiveLines).height();
        reference.end();
        auto tightStock = label;
        tightStock.insert("height", (previousHeight + topInset + feedOffset - 1) / 12.0);
        QVERIFY(preview(tightStock, {compact}).value("fits").toBool());
        auto first = compact;
        first.insert("text", "A");
        auto second = first;
        second.insert("sameLine", true);
        auto joined = first;
        joined.insert("text", "A A");
        QCOMPARE(preview(label, {first, second}).value("image"), preview(label, {joined}).value("image"));
        QVERIFY(preview(label, {first, first}).value("image") != preview(label, {joined}).value("image"));

        auto splitFirst = first;
        splitFirst.insert("text", "A\nA");
        joined.insert("text", "A\nA A");
        QCOMPARE(preview(label, {splitFirst, second}).value("image"), preview(label, {joined}).value("image"));
        auto missing = first;
        missing.insert("text", "");
        QCOMPARE(preview(label, {first, missing, second}).value("image"), preview(label, {first, first}).value("image"));

        second.insert("points", 14);
        second.insert("bold", true);
        const auto mixed = previewImage(backend.preview(label, {first, second}, true));
        const auto inkBounds = [&](const QColor &color) {
            QRect bounds;
            for (int y = 0; y < mixed.height(); ++y) {
                for (int x = 0; x < mixed.width(); ++x) {
                    if (mixed.pixelColor(x, y) == color)
                        bounds |= QRect(x, y, 1, 1);
                }
            }
            return bounds;
        };
        const auto leftInk = inkBounds(QColor("#8be9fd"));
        const auto rightInk = inkBounds(QColor("#ff79c6"));
        QVERIFY(!leftInk.isEmpty() && !rightInk.isEmpty());
        QVERIFY(leftInk.right() < rightInk.left());
        QVERIFY(leftInk.top() <= rightInk.bottom() && rightInk.top() <= leftInk.bottom());
        QVERIFY(leftInk.height() < rightInk.height());

        auto moved = first;
        moved.insert("colorIndex", 1);
        const auto plain = preview(label, {first});
        for (const auto &entry : appThemes()) {
            const auto theme = entry.toMap();
            backend.setPreviewTheme(theme);
            const auto themed = previewImage(backend.preview(label, {moved}, true));
            QCOMPARE(themed.pixelColor(0, 0), QColor(theme.value("background").toString()));
            const QColor ink(theme.value("fields").toStringList().at(1));
            bool found = false;
            for (int y = 0; y < themed.height() && !found; ++y)
                for (int x = 0; x < themed.width() && !found; ++x)
                    found = themed.pixelColor(x, y) == ink;
            QVERIFY(found);
            QCOMPARE(preview(label, {moved}), plain);
        }
        backend.setPreviewTheme(themeNamed("dracula"));

        auto longWord = first;
        const auto monospace = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        longWord.insert("font", monospace.family());
        longWord.insert("text", "AAAAAAA");
        font.setFamily(monospace.family());
        const auto letterWidth = QFontMetricsF(font, &referenceSize).horizontalAdvance('A');
        auto narrowStock = label;
        narrowStock.insert("width", (qCeil(letterWidth * 4.2) + sideInset + qMax(sideInset, leftOffset)) / 12.0);
        const auto hyphenated = preview(narrowStock, {longWord});
        QVERIFY(hyphenated.value("fits").toBool());
        auto explicitHyphen = longWord;
        explicitHyphen.insert("text", QStringLiteral("AAA\u00adAAAA"));
        QCOMPARE(hyphenated.value("image"), preview(narrowStock, {explicitHyphen}).value("image"));
        explicitHyphen.insert("text", "AAA\nAAAA");
        QVERIFY(hyphenated.value("image") != preview(narrowStock, {explicitHyphen}).value("image"));

        auto overflow = lines.at(0).toMap();
        overflow.insert("text", QString(100, 'W'));
        QVERIFY(!preview(label, {overflow}).value("fits").toBool());
#ifdef Q_OS_LINUX
        auto pdfPath = dir.filePath("label.pdf");
        QPageSize simulatedStock;
        QMarginsF simulatedMargins(0, 1, 0, 1);
        QTimer finishDialog;
        connect(&finishDialog, &QTimer::timeout, this, [&] {
            for (auto *widget : QApplication::topLevelWidgets()) {
                if (auto *dialog = qobject_cast<QPrintDialog *>(widget); dialog && dialog->isVisible()) {
                    dialog->printer()->setOutputFormat(QPrinter::PdfFormat);
                    dialog->printer()->setOutputFileName(pdfPath);
                    if (simulatedStock.isValid())
                        dialog->printer()->setPageSize(simulatedStock);
                    dialog->printer()->setPageMargins(simulatedMargins, QPageLayout::Millimeter);
                    finishDialog.stop();
                    dialog->QDialog::done(QDialog::Accepted);
                    return;
                }
            }
        });
        finishDialog.start(25);
        const QVariantMap job = {{"label", label}, {"lines", lines}};
        QVERIFY2(backend.printBatch({job, job}), qPrintable(backend.status()));
        QFile pdf(pdfPath);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const auto data = pdf.readAll();
        QVERIFY(data.startsWith("%PDF-"));
        QVERIFY(data.contains("/Count 2"));
        QVERIFY(!data.contains("/Subtype /Image"));
        const QRegularExpression pageSize(R"(/MediaBox\s*\[\s*0\s+0\s+([\d.]+)\s+([\d.]+)\s*\])");
        const auto mediaBox = pageSize.match(QString::fromLatin1(data));
        QVERIFY(mediaBox.hasMatch());
        QVERIFY(qAbs(mediaBox.captured(1).toDouble() - 90.0) < 1);
        QVERIFY(qAbs(mediaBox.captured(2).toDouble() - 72.0) < 1);

        simulatedStock = QPageSize(QSizeF(18, 19), QPageSize::Millimeter, "Small label", QPageSize::ExactMatch);
        simulatedMargins = QMarginsF(4, 4, 3, 1);
        auto wideLine = lines.first().toMap();
        wideLine.insert("text", "WWWWWW");
        const QVariantList wideLines{wideLine};
        QVERIFY(preview(label, wideLines).value("fits").toBool());
        const QVariantMap wideJob{{"label", label}, {"lines", wideLines}};
        for (const bool printerMargins : {false, true}) {
            QVERIFY(backend.savePrintSettings(1.25, 1, {}, "in", printerMargins));
            pdfPath = dir.filePath(printerMargins ? "driver-margins.pdf" : "app-margins.pdf");
            finishDialog.start(25);
            QVERIFY2(backend.printBatch({job, wideJob}), qPrintable(backend.status()));
            QFile smallPdf(pdfPath);
            QVERIFY(smallPdf.open(QIODevice::ReadOnly));
            QVERIFY(smallPdf.readAll().contains("/Count 2"));
        }
#endif
    }
};

QTEST_MAIN(SpineLabelTests)
#include "spinelabels_tests.moc"
