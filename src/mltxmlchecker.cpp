/*
 * Copyright (c) 2014-2027 Meltytech, LLC
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "mltxmlchecker.h"

#include "Logger.h"
#include "mltcontroller.h"
#include "namedtemporaryfile.h"
#include "proxymanager.h"
#include "settings.h"
#include "shotcut_mlt_properties.h"
#include "util.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QRegularExpression>
#include <QUrl>

#include <clocale>
#include <utime.h>

static QString getPrefix(const QString &name, const QString &value);

static bool isMltClass(const QString &name)
{
    return name == "profile" || name == "producer" || name == "filter" || name == "playlist"
           || name == "tractor" || name == "track" || name == "transition" || name == "consumer"
           || name == "chain" || name == "link";
}

static bool isNetworkResource(const QString &string)
{
    // Check if it looks like a qualified URL. Try parsing it and see.
    QRegularExpression schemaTest(QLatin1String("^[a-zA-Z]{2,}\\:.*"));
    // Not actually checking network URL due to latency and transience.
    return (schemaTest.match(string).hasMatch() && QUrl(string).isValid()
            && !string.startsWith("plain:"));
}

static bool isNumericProperty(const QString &name)
{
    return name == "length" || name == "geometry" || name == "rect" || name == "warp_speed";
}

static int cairoBlendModeToCompositing(QString mode, bool *isExact = nullptr)
{
    mode = mode.trimmed().toLower();
    if (isExact)
        *isExact = true;

    if (mode == "normal")
        return 0; // source over
    if (mode == "add")
        return 12; // plus
    if (mode == "saturate") {
        if (isExact)
            *isExact = false;
        return 12; // closest available
    }
    if (mode == "multiply")
        return 13;
    if (mode == "screen")
        return 14;
    if (mode == "overlay")
        return 15;
    if (mode == "darken")
        return 16;
    if (mode == "lighten")
        return 17;
    if (mode == "colordodge")
        return 18;
    if (mode == "colorburn")
        return 19;
    if (mode == "hardlight")
        return 20;
    if (mode == "softlight")
        return 21;
    if (mode == "difference")
        return 22;
    if (mode == "exclusion")
        return 23;

    if (isExact)
        *isExact = false;
    return 0;
}

static void applyServiceReplacement(QString &mlt_service,
                                    const QString &new_mlt_service,
                                    QVector<QPair<QString, QString>> &properties,
                                    const QString &newFilterName,
                                    bool &isConverted)
{
    if (new_mlt_service == mlt_service)
        return;
    bool hasFilterProp = false;
    for (auto &p : properties) {
        if (p.first == "mlt_service") {
            p.second = new_mlt_service;
            isConverted = true;
        } else if (p.first == kShotcutFilterProperty) {
            p.second = newFilterName;
            hasFilterProp = true;
        }
    }
    if (!hasFilterProp && !newFilterName.isEmpty())
        properties << QPair<QString, QString>(kShotcutFilterProperty, newFilterName);
    mlt_service = new_mlt_service;
}

static void prefixProperties(QVector<QPair<QString, QString>> &properties,
                             const QStringList &names,
                             const QString &prefix)
{
    for (auto &p : properties) {
        if (names.contains(p.first))
            p.first.prepend(prefix);
    }
}

static void stripPropertyPrefix(QVector<QPair<QString, QString>> &properties, const QString &prefix)
{
    for (auto &p : properties) {
        if (p.first.startsWith(prefix))
            p.first.remove(0, prefix.size());
    }
}

static void remapBluescreen0rProperties(QVector<QPair<QString, QString>> &properties,
                                        const QString &prefix,
                                        bool toVulkan)
{
    static const std::pair<QLatin1String, QLatin1String> kMap[] = {
        {QLatin1String("0"), QLatin1String("param.color")},
        {QLatin1String("1"), QLatin1String("param.distance")},
        {QLatin1String("2"), QLatin1String("param.invert")},
    };
    if (toVulkan) {
        const QString threadsKey = prefix + QLatin1String("threads");
        properties.removeIf([&](const auto &prop) { return prop.first == threadsKey; });
    } else {
        properties.removeIf([](const auto &prop) {
            return prop.first == "mlt_image_format"
                   && (prop.second == "private" || prop.second == "vulkan");
        });
    }
    for (auto &p : properties) {
        for (const auto &[frei0rKey, placeboKey] : kMap) {
            if (p.first == prefix + (toVulkan ? frei0rKey : placeboKey)) {
                p.first = prefix + (toVulkan ? placeboKey : frei0rKey);
                break;
            }
        }
    }
}

static void convertMaskBluescreen0r(QVector<QPair<QString, QString>> &properties, bool toVulkan)
{
    const QString targetFilter = toVulkan ? QStringLiteral("placebo.frei0r.bluescreen0r")
                                          : QStringLiteral("frei0r.bluescreen0r");
    const QString fromShotcutFilter = toVulkan ? QStringLiteral("maskChromaKey")
                                               : QStringLiteral("vulkanMaskChromaKey");
    const QString toShotcutFilter = toVulkan ? QStringLiteral("vulkanMaskChromaKey")
                                             : QStringLiteral("maskChromaKey");
    remapBluescreen0rProperties(properties, QStringLiteral("filter."), toVulkan);
    bool hasFilterProp = false;
    for (auto &p : properties) {
        if (p.first == "filter") {
            p.second = targetFilter;
        } else if (p.first == kShotcutFilterProperty) {
            hasFilterProp = true;
            if (p.second == fromShotcutFilter)
                p.second = toShotcutFilter;
        }
    }
    if (!hasFilterProp)
        properties << QPair<QString, QString>(kShotcutFilterProperty, toShotcutFilter);
}

MltXmlChecker::MltXmlChecker()
    : m_needsMovit(false)
    , m_needsVulkan(false)
    , m_needsCPU(false)
    , m_hasEffects(false)
    , m_isConverted(false)
    , m_isCorrected(false)
    , m_isUpdated(false)
    , m_failedToCreateTemporaryFile(false)
    , m_decimalPoint('.')
    , m_numericValueChanged(false)
    , m_isTractorTransition(false)
{
    m_unlinkedFilesModel.setColumnCount(ColumnCount);
}

QXmlStreamReader::Error MltXmlChecker::check(const QString &fileName)
{
    LOG_DEBUG() << "begin";
    m_failedToCreateTemporaryFile = false;

    QFile file(fileName);
    m_tempFile.reset(new NamedTemporaryFile(
        QFileInfo(fileName).dir().filePath(QStringLiteral("shotcut-XXXXXX.mlt"))));
    const bool sourceOpened = file.open(QIODevice::ReadOnly | QIODevice::Text);
    // The sanitized rewrite is a sibling of the project. A read-only directory
    // cannot create it. Success here would load the original XML, including
    // HTML-generator source. This is not CustomError: that means an
    // incompatible Shotcut version.
    if (sourceOpened && !m_tempFile->open()) {
        LOG_ERROR() << "Failed to create" << m_tempFile->fileName();
        m_failedToCreateTemporaryFile = true;
        return QXmlStreamReader::NotWellFormedError;
    }
    if (sourceOpened) {
        m_tempFile->resize(0);
        m_fileInfo = QFileInfo(fileName);
        m_xml.setDevice(&file);
        m_newXml.setDevice(m_tempFile.data());
        m_newXml.setAutoFormatting(true);
        m_newXml.setAutoFormattingIndent(2);
        if (m_xml.readNextStartElement()) {
            if (m_xml.name().toString() == "mlt") {
                m_newXml.writeStartDocument();
                m_newXml.writeCharacters("\n");
                m_newXml.writeStartElement("mlt");
                foreach (QXmlStreamAttribute a, m_xml.attributes()) {
                    if (a.name().toString().toUpper() == "LC_NUMERIC") {
                        QString value = a.value().toString().toUpper();
                        m_newXml.writeAttribute("LC_NUMERIC", "C");
                        MLT.resetLocale();
                        m_decimalPoint = '.';
                    } else if (a.name().toString().toLower() == "version") {
                        m_mltVersion = QVersionNumber::fromString(a.value());
                    } else if (a.name().toString().toLower() == "title") {
                        m_newXml.writeAttribute(a.name().toString(),
                                                "Shotcut version " SHOTCUT_VERSION);
                        auto parts = a.value().split(' ');
                        LOG_DEBUG() << parts;
                        if (parts.size() > 2 && parts[1].toString() == "version") {
                            m_shotcutVersion = parts[2].toString();
                        }
                    } else {
                        m_newXml.writeAttribute(a);
                    }
                }
                if (!checkMltVersion()) {
                    return QXmlStreamReader::CustomError;
                }

                readMlt();
                m_newXml.writeEndElement(); // </mlt>
                m_newXml.writeEndDocument();
                m_isCorrected = m_isCorrected || m_numericValueChanged;
            } else {
                m_xml.raiseError(QObject::tr("The file is not a MLT XML file."));
            }
        }
    }
    LOG_DEBUG() << m_tempFile->fileName();
    if (m_tempFile->isOpen()) {
        m_tempFile->close();

        // Useful for debugging
        //        m_tempFile->open();
        //        LOG_DEBUG() << m_tempFile->readAll().constData();
        //        m_tempFile->close();
    }
    LOG_DEBUG() << "end" << m_xml.errorString();
    return m_xml.error();
}

QString MltXmlChecker::errorString() const
{
    return m_xml.errorString();
}

void MltXmlChecker::readMlt()
{
    Q_ASSERT(m_xml.isStartElement() && m_xml.name().toString() == "mlt");
    bool isPropertyElement = false;

    while (!m_xml.atEnd()) {
        switch (m_xml.readNext()) {
        case QXmlStreamReader::Characters:
            if (!isPropertyElement)
                m_newXml.writeCharacters(m_xml.text().toString());
            break;
        case QXmlStreamReader::Comment:
            m_newXml.writeComment(m_xml.text().toString());
            break;
        case QXmlStreamReader::DTD:
            m_newXml.writeDTD(m_xml.text().toString());
            break;
        case QXmlStreamReader::EntityReference:
            m_newXml.writeEntityReference(m_xml.name().toString());
            break;
        case QXmlStreamReader::ProcessingInstruction:
            m_newXml.writeProcessingInstruction(m_xml.processingInstructionTarget().toString(),
                                                m_xml.processingInstructionData().toString());
            break;
        case QXmlStreamReader::StartDocument:
            m_newXml.writeStartDocument(m_xml.documentVersion().toString(),
                                        m_xml.isStandaloneDocument());
            break;
        case QXmlStreamReader::EndDocument:
            m_newXml.writeEndDocument();
            break;
        case QXmlStreamReader::StartElement: {
            const auto element = m_xml.name().toString();
            isPropertyElement = false;
            if (element == "property") {
                isPropertyElement = true;
                const QString name = m_xml.attributes().value("name").toString();
                if (Mlt::Controller::isHtmlGeneratorStateProperty(name)) {
                    // Drop HTML generator source.
                    m_xml.readElementText();
                    m_isUpdated = true;
                } else if (isMltClass(mlt_class)) {
                    m_properties << MltProperty(name, m_xml.readElementText());
                }
            } else {
                if (element == "tractor")
                    m_isTractorTransition = false;
                processProperties();
                m_newXml.writeStartElement(m_xml.namespaceUri().toString(), element);
                if (isMltClass(element))
                    mlt_class = element;
                checkInAndOutPoints(); // This also copies the attributes.
            }
            break;
        }
        case QXmlStreamReader::EndElement: {
            const auto element = m_xml.name().toString();
            if (element != "property") {
                if (!m_isTractorTransition && element == "tractor") {
                    const bool needsConversion = m_isConverted
                                                 || (m_needsCPU
                                                     && (Settings.isMovit() || Settings.isVulkan()))
                                                 || (m_needsMovit && !Settings.isMovit())
                                                 || (m_needsVulkan && !Settings.isVulkan());
                    if (needsConversion) {
                        m_newXml.writeStartElement("property");
                        m_newXml.writeAttribute("name", kShotcutProjectProcessingMode);
                        m_newXml.writeCharacters(
                            Settings.processingModeStr(Settings.processingMode()));
                        m_newXml.writeEndElement();

                    } else if (!m_processingMode.isEmpty()) {
                        m_newXml.writeStartElement("property");
                        m_newXml.writeAttribute("name", kShotcutProjectProcessingMode);
                        m_newXml.writeCharacters(m_processingMode);
                        m_newXml.writeEndElement();
                    }
                }
                processProperties();
                m_newXml.writeEndElement();
                if (isMltClass(element))
                    mlt_class.clear();
            }
        } break;
        default:
            break;
        }
    }
}

void MltXmlChecker::processProperties()
{
    QString mlt_service;
    QVector<MltProperty> newProperties;
    m_resource.clear();

    // First pass: collect information about mlt_service and resource.
    foreach (MltProperty p, m_properties) {
        // Get the name of the MLT service.
        if (p.first == "mlt_service") {
            mlt_service = p.second;
        } else if (p.first == kShotcutHashProperty) {
            m_resource.hash = p.second;
        } else if (p.first.startsWith(kIsProxyProperty)) {
            m_resource.isProxy = true;
        } else if (p.first == kShotcutProjectProcessingMode) {
            m_processingMode = p.second;
            if (!m_processingMode.isEmpty()
                && Settings.processingModeId(m_processingMode) == Settings.processingMode())
                m_needsCPU = false;
            // Exclude it & rewrite at the end of the last tractor
            continue;
        } else if (p.first == kShotcutTransitionProperty) {
            m_isTractorTransition = true;
        } else if (isNumericProperty(p.first)) {
            checkNumericString(p.second);
        } else if (p.first == "resource" && mlt_service == "webvfx" && fixWebVfxPath(p.second)) {
        } else if (readResourceProperty(p.first, p.second)) {
#ifdef Q_OS_WIN
            fixVersion1701WindowsPathBug(p.second);
#endif
            // Check timewarp producer's resource property prefix.
            QString prefix = getPrefix(p.first, p.second);
            if (!prefix.isEmpty() && prefix != "plain:") {
                if (checkNumericString(prefix))
                    p.second = prefix + p.second.mid(p.second.indexOf(':') + 1);
            }
            fixUnlinkedFile(p.second);
        }
        newProperties << MltProperty(p.first, p.second);
    }

    if (mlt_class == "filter" || mlt_class == "transition" || mlt_class == "producer"
        || mlt_class == "chain" || mlt_class == "link") {
        checkGpuEffects(mlt_service, newProperties);
        checkCpuEffects(mlt_service);
        checkUnlinkedFile(mlt_service);
        checkIncludesSelf(newProperties);
        checkLumaAlphaOver(mlt_service, newProperties);
        updateMaskApply(mlt_service, newProperties);
        checkAudioGain(mlt_service, newProperties);
        replaceWebVfxCropFilters(mlt_service, newProperties);
        replaceWebVfxChoppyFilter(mlt_service, newProperties);
        replaceGpuServices(mlt_service, newProperties);
        bool proxyEnabled = Settings.proxyEnabled();
        if (proxyEnabled)
            checkForProxy(mlt_service, newProperties);

        // Second pass: amend property values.
        bool relinkMismatch = !m_resource.hash.isEmpty() && !m_resource.newHash.isEmpty()
                              && m_resource.hash != m_resource.newHash;
        m_properties = newProperties;
        newProperties.clear();
        foreach (MltProperty p, m_properties) {
            // Fix some properties if re-linked file.
            if (p.first == kShotcutHashProperty) {
                if (!m_resource.newHash.isEmpty())
                    p.second = m_resource.newHash;
            } else if (p.first == kShotcutCaptionProperty) {
                if (!m_resource.newDetail.isEmpty())
                    p.second = Util::baseName(m_resource.newDetail);
            } else if (p.first == kShotcutDetailProperty) {
                // We no longer save this (leaks absolute paths).
                p.second.clear();
            } else if (relinkMismatch && p.first == "audio_index") {
                // Reset stream index properties if re-linked file is different.
                p.second = QString::number(m_resource.audio_index);
            } else if (relinkMismatch && p.first == "astream") {
                p.second = "0";
            } else if (relinkMismatch && p.first == "video_index") {
                p.second = QString::number(m_resource.video_index);
            } else if (relinkMismatch && p.first == "vstream") {
                p.second = "0";
            } else if (relinkMismatch && p.first.startsWith("meta.")) {
                // Remove meta properties if re-linked file is different.
                p.second.clear();
            } else if ((proxyEnabled && m_resource.notProxyMeta && p.first.startsWith("meta."))
                       || (!proxyEnabled && m_resource.isProxy
                           && (p.first == kIsProxyProperty || p.first.startsWith("meta.")))) {
                // Remove meta properties if they misrepresent proxy/original
                p.second.clear();
                m_isUpdated = true;
            }

            if (!p.second.isEmpty())
                newProperties << MltProperty(p.first, p.second);
        }
    }

    // Write all of the properties.
    foreach (MltProperty p, newProperties) {
        m_newXml.writeStartElement("property");
        m_newXml.writeAttribute("name", p.first);
        m_newXml.writeCharacters(p.second);
        m_newXml.writeEndElement();
    }
    m_properties.clear();
}

void MltXmlChecker::checkInAndOutPoints()
{
    Q_ASSERT(m_xml.isStartElement());

    // Fix numeric values of in and out point attributes.
    foreach (QXmlStreamAttribute a, m_xml.attributes()) {
        if (a.name().toString() == "in" || a.name().toString() == "out") {
            QString value = a.value().toString();
            if (checkNumericString(value)) {
                m_newXml.writeAttribute(a.name().toString(), value);
                continue;
            }
        }
        m_newXml.writeAttribute(a);
    }
}

bool MltXmlChecker::checkNumericString(QString &value)
{
    // Determine if there is a decimal point inconsistent with locale.
    if (!value.contains(m_decimalPoint) && (value.contains('.') || value.contains(','))) {
        value.replace(',', m_decimalPoint);
        value.replace('.', m_decimalPoint);
        m_numericValueChanged = true;
        return true;
    }
    return false;
}

bool MltXmlChecker::fixWebVfxPath(QString &resource)
{
    // The path, if absolute, should start with the Shotcut executable path.
    QFileInfo fi(resource);
    if (fi.isAbsolute() || Util::hasDriveLetter(resource)) {
        QDir appPath(QCoreApplication::applicationDirPath());

#if defined(Q_OS_MAC)
        // Leave the MacOS directory
        appPath.cdUp();
#elif defined(Q_OS_UNIX) && !defined(Q_OS_MAC)
        // Leave the bin directory on Linux.
        appPath.cdUp();
#endif
        if (!resource.startsWith(appPath.path())) {
            // Locate "share/shotcut" and replace the front of it with appPath.
            int i = resource.indexOf("/share/shotcut/");
#if defined(Q_OS_MAC)
            if (i == -1)
                i = resource.indexOf("/Resources/shotcut/");
#endif
            if (i >= 0) {
                resource.replace(0, i, appPath.path());
                m_isUpdated = true;
                return true;
            }
        }
    }
    return false;
}

static QString getPrefix(const QString &name, const QString &value)
{
    int length = 0;

    // Webvfx and timewarp are only using "resource".
    if (name == "resource") {
        const QString plain("plain:");
        // webvfx "plain:"
        if (value.startsWith(plain)) {
            return plain;
        } else {
            // timewarp speed parameter
            length = value.indexOf(':');
            if (length > 0) {
                bool isNumeric = true;
                for (int i = 0; i < length && isNumeric; i++) {
                    if (!value[i].isDigit() && value[i] != '.' && value[i] != ',')
                        isNumeric = false;
                }
                if (isNumeric)
                    return value.left(length + 1); // include the colon
            }
        }
    }
    return QString();
}

static QString getSuffix(const QString &name, const QString &value)
{
    // avformat is only using "resource"
    if (name == "resource") {
        const QString queryDelimiter("\\?");
        const auto i = value.lastIndexOf(queryDelimiter);
        // webvfx "plain:"
        if (i > 0) {
            return value.mid(i);
        }
    }
    return QString();
}

bool MltXmlChecker::readResourceProperty(const QString &name, QString &value)
{
    if (mlt_class == "filter" || mlt_class == "transition" || mlt_class == "producer"
        || mlt_class == "chain" || mlt_class == "link")
        if (name == "resource" || name == "src" || name == "filename" || name == "luma"
            || name == "luma.resource" || name == "composite.luma" || name == "producer.resource"
            || name == "av.file" || name == "warp_resource") {
            // Handle special prefix such as "plain:" or speed.
            m_resource.prefix = getPrefix(name, value);
            m_resource.suffix = getSuffix(name, value);
            auto filePath = value.mid(m_resource.prefix.size());
            filePath = filePath.left(filePath.size() - m_resource.suffix.size());
            // Save the resource name (minus prefix) for later check for unlinked files.
            m_resource.info.setFile(filePath);
            if (!isNetworkResource(value) && m_resource.info.isRelative()
                && !Util::hasDriveLetter(value))
                m_resource.info.setFile(m_fileInfo.canonicalPath(), m_resource.info.filePath());
            return true;
        }
    return false;
}

void MltXmlChecker::checkGpuEffects(const QString &mlt_service,
                                    const QVector<MltProperty> &properties)
{
    // Check for GPU effects.
    if (!MLT.isAudioFilter(mlt_service))
        m_hasEffects = true;
    if (MLT.isVulkanFilter(mlt_service)) {
        m_needsVulkan = true;
    } else if (MLT.isGpuFilter(mlt_service)) {
        m_needsMovit = true;
    } else if (mlt_service == "crop") {
        for (const auto &p : properties) {
            if (p.first == kShotcutFilterProperty) {
                if (p.second == "placebo.crop")
                    m_needsVulkan = true;
                else if (p.second == "movit.crop")
                    m_needsMovit = true;
                break;
            }
        }
    } else if (mlt_service == "mask_start") {
        for (const auto &p : properties) {
            if (p.first == "filter") {
                if (MLT.isVulkanFilter(p.second))
                    m_needsVulkan = true;
                else if (MLT.isGpuFilter(p.second))
                    m_needsMovit = true;
                break;
            }
        }
    } else if (mlt_service == "mask_apply") {
        for (const auto &p : properties) {
            if (p.first == "transition") {
                if (MLT.isVulkanFilter(p.second))
                    m_needsVulkan = true;
                else if (MLT.isGpuFilter(p.second))
                    m_needsMovit = true;
                break;
            }
        }
    }
}

void MltXmlChecker::checkCpuEffects(const QString &mlt_service)
{
    const bool isCpuOnlyService = mlt_service.startsWith("qtblend")
                                  || mlt_service.startsWith("frei0r.cairoblend")
                                  || mlt_service == "cairoblend_mode" || mlt_service == "luma"
                                  || mlt_service.startsWith("choppy");
    if (!isCpuOnlyService)
        return;

    // If the project explicitly targets the current processing mode, do not
    // force conversion prompts based on CPU-only service detection.
    if (!m_processingMode.isEmpty()
        && Settings.processingModeId(m_processingMode) == Settings.processingMode())
        return;

    if (isCpuOnlyService)
        m_needsCPU = true;
}

void MltXmlChecker::checkUnlinkedFile(const QString &mlt_service)
{
    // Check for an unlinked file.
    const QString fileName = m_resource.info.fileName();
    const QString filePath = QDir::toNativeSeparators(m_resource.info.filePath());
    // not the color producer
    if (!mlt_service.isEmpty() && mlt_service != "color" && mlt_service != "colour")
        // not a builtin luma wipe file
        if ((mlt_service != "luma" && mlt_service != "movit.luma_mix"
             && mlt_service != "placebo.luma_mix" && mlt_service != "placebo.source_matte")
            || !fileName.startsWith('%'))
            // not a Stabilize filter without Analyze results
            if (fileName != "vidstab.trf")
                // not the generic <producer> resource
                if (fileName != "<producer>")
                    // not an invalid <tractor>
                    if (fileName != "<tractor>")
                        // not an invalid blank
                        if (mlt_service != "blank" || fileName != "blank")
                            // not a URL
                            if (!m_resource.info.filePath().isEmpty()
                                && !isNetworkResource(m_resource.info.filePath()))
                                // not an image sequence
                                if ((mlt_service != "pixbuf" && mlt_service != "qimage")
                                    || fileName.indexOf('%') == -1)
                                    // file does not exist
                                    if (!m_resource.info.exists())
                                        // not already in the model
                                        if (m_unlinkedFilesModel
                                                .findItems(filePath,
                                                           Qt::MatchFixedString
                                                               | Qt::MatchCaseSensitive)
                                                .isEmpty()) {
                                            LOG_ERROR()
                                                << "file not found: " << m_resource.info.filePath();
                                            QIcon icon(
                                                ":/icons/oxygen/32x32/status/task-reject.png");
                                            QStandardItem *item = new QStandardItem(icon, filePath);
                                            item->setToolTip(item->text());
                                            item->setData(m_resource.hash, ShotcutHashRole);
                                            m_unlinkedFilesModel.appendRow(item);
                                        }
}

bool MltXmlChecker::fixUnlinkedFile(QString &value)
{
    // Replace unlinked files if model is populated with replacements.
    for (int row = 0; row < m_unlinkedFilesModel.rowCount(); ++row) {
        const QStandardItem *replacement = m_unlinkedFilesModel.item(row, ReplacementColumn);
        if (replacement && !replacement->text().isEmpty()
            && m_unlinkedFilesModel.item(row, MissingColumn)->text()
                   == QDir::toNativeSeparators(m_resource.info.filePath())) {
            m_resource.info.setFile(replacement->text());
            m_resource.newDetail = replacement->text();
            m_resource.newHash = replacement->data(ShotcutHashRole).toString();
            value = QDir::fromNativeSeparators(replacement->text());
            // Convert to relative path if possible.
            if (value.startsWith(m_fileInfo.canonicalPath() + "/"))
                value = value.mid(m_fileInfo.canonicalPath().size() + 1);
            // Restore special prefix such as "plain:" or speed value.
            value.prepend(m_resource.prefix);
            value.append(m_resource.suffix);
            m_isCorrected = true;

            Mlt::Producer producer(MLT.profile(), m_resource.info.filePath().toUtf8().constData());
            if (producer.is_valid() && !::qstrcmp(producer.get("mlt_service"), "avformat")) {
                m_resource.audio_index = producer.get_int("audio_index");
                m_resource.video_index = producer.get_int("video_index");
            }
            return true;
        }
    }
    return false;
}

bool MltXmlChecker::fixVersion1701WindowsPathBug(QString &value)
{
    if (value.size() >= 3 && value[0] == '/' && value[2] == ':') {
        value.remove(0, 1);
        m_isCorrected = true;
        return true;
    }
    return false;
}

void MltXmlChecker::checkIncludesSelf(QVector<MltProperty> &properties)
{
    if (m_resource.info.canonicalFilePath() == m_fileInfo.canonicalFilePath()) {
        LOG_WARNING() << "This project tries to include itself; breaking that!";
        for (auto &p : properties) {
            if (p.first == "mlt_service")
                p.second.clear();
            else if (p.first == "resource")
                p.second = "+INVALID.txt";
        }
        properties << MltProperty(kShotcutCaptionProperty, "INVALID");
        m_isCorrected = true;
    }
}

void MltXmlChecker::updateMaskApply(const QString &mlt_service, QVector<MltProperty> &properties)
{
    if (mlt_service == "mask_apply") {
        for (auto &p : properties) {
            if (p.first == "transition") {
                if (p.second != "qtblend" && p.second != "placebo.blend") {
                    p.second = "qtblend";
                    m_isUpdated = true;
                }
                break;
            }
        }
    }
}

void MltXmlChecker::checkAudioGain(const QString &mlt_service, QVector<MltProperty> &properties)
{
    if (mlt_service == "volume") {
        bool found = false;
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty) {
                found = true;
            }
        }
        if (!found) {
            properties << MltProperty(kShotcutFilterProperty, "audioGain");
            m_isUpdated = true;
        }
    }
}

void MltXmlChecker::replaceGpuServices(QString &mlt_service, QVector<MltProperty> &properties)
{
    if (Settings.isVulkan()) {
        replaceWithVulkan(mlt_service, properties);
    } else if (Settings.isMovit()) {
        replaceVulkanWithMovit(mlt_service, properties);
        // Only convert the transitions (including track blenders) and blend_mode from CPU.
        // CPU filters still work in GPU mode, and the user can choose to replace them.
        auto new_mlt_service = mlt_service;
        QString newFilterName;
        if (mlt_service == "luma") {
            new_mlt_service = "movit.luma_mix";
        } else if (mlt_service == "qtblend") {
            new_mlt_service = "movit.overlay";
        } else if (mlt_service == "frei0r.cairoblend") {
            new_mlt_service = "movit.overlay";
            for (auto &p : properties) {
                if (p.first == "1") {
                    bool isExact = false;
                    const int compositing = cairoBlendModeToCompositing(p.second, &isExact);
                    if (!isExact) {
                        LOG_WARNING() << "Approximating frei0r.cairoblend blend mode" << p.second
                                      << "to movit.overlay compositing" << compositing;
                    }
                    p.first = "compositing";
                    p.second = QString::number(compositing);
                }
            }
        } else if (mlt_service == "qtblend_mode") {
            new_mlt_service = "movit.overlay_mode";
            newFilterName = "movitBlendMode";
        } else if (mlt_service == "cairoblend_mode") {
            new_mlt_service = "movit.overlay_mode";
            newFilterName = "movitBlendMode";
            for (auto &p : properties) {
                if (p.first == "mode") {
                    bool isExact = false;
                    const int compositing = cairoBlendModeToCompositing(p.second, &isExact);
                    if (!isExact) {
                        LOG_WARNING() << "Approximating cairoblend_mode blend mode" << p.second
                                      << "to movit.overlay_mode mode" << compositing;
                    }
                    p.second = QString::number(compositing);
                }
            }
        }
        applyServiceReplacement(mlt_service,
                                new_mlt_service,
                                properties,
                                newFilterName,
                                m_isConverted);
    } else {
        replaceVulkanWithMovit(mlt_service, properties);
        replaceMovitWithCpu(mlt_service, properties);
    }
}

void MltXmlChecker::replaceWithVulkan(QString &mlt_service, QVector<MltProperty> &properties)
{
    auto new_mlt_service = mlt_service;
    QString newFilterName;
    if (mlt_service == "luma" || mlt_service == "movit.luma_mix") {
        new_mlt_service = "placebo.luma_mix";
    } else if (mlt_service == "qtblend" || mlt_service == "movit.overlay") {
        new_mlt_service = "placebo.blend";
        for (auto &p : properties) {
            if (p.first == "compositing") {
                p.first = "mode";
                break;
            }
        }
    } else if (mlt_service == "frei0r.cairoblend") {
        new_mlt_service = "placebo.blend";
        for (auto &p : properties) {
            if (p.first == "1") {
                bool isExact = false;
                const int compositing = cairoBlendModeToCompositing(p.second, &isExact);
                if (!isExact) {
                    LOG_WARNING() << "Approximating frei0r.cairoblend blend mode" << p.second
                                  << "to placebo.blend mode" << compositing;
                }
                p.first = "mode";
                p.second = QString::number(compositing);
            }
        }
    } else if (mlt_service == "qtblend_mode" || mlt_service == "movit.overlay_mode") {
        new_mlt_service = "placebo.blend_mode";
        newFilterName = "vulkanBlendMode";
    } else if (mlt_service == "cairoblend_mode") {
        new_mlt_service = "placebo.blend_mode";
        newFilterName = "vulkanBlendMode";
        for (auto &p : properties) {
            if (p.first == "mode") {
                bool isExact = false;
                const int compositing = cairoBlendModeToCompositing(p.second, &isExact);
                if (!isExact) {
                    LOG_WARNING() << "Approximating cairoblend_mode blend mode" << p.second
                                  << "to placebo.blend_mode mode" << compositing;
                }
                p.second = QString::number(compositing);
            }
        }
    } else if (mlt_service == "movit.blur") {
        new_mlt_service = "placebo.movit.blur";
        prefixProperties(properties, {QStringLiteral("radius")}, QStringLiteral("param."));
    } else if (mlt_service == "crop") {
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty && p.second == "movit.crop") {
                p.second = "placebo.crop";
                m_isConverted = true;
                break;
            }
        }
    } else if (mlt_service == "movit.diffusion") {
        new_mlt_service = "placebo.movit.diffusion";
        for (auto &p : properties) {
            if (p.first == "radius") {
                p.first = "param.radius";
            } else if (p.first == "mix") {
                p.first = "param.mix_amount";
            }
        }
    } else if (mlt_service == "movit.flip") {
        new_mlt_service = "avfilter.vflip_vulkan";
    } else if (mlt_service == "movit.glow") {
        new_mlt_service = "placebo.movit.glow";
        prefixProperties(properties,
                         {QStringLiteral("radius"),
                          QStringLiteral("blur_mix"),
                          QStringLiteral("highlight_cutoff")},
                         QStringLiteral("param."));
    } else if (mlt_service == "movit.lift_gamma_gain") {
        new_mlt_service = "placebo.movit.lift_gamma_gain";
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty && p.second == "movitContrast") {
                newFilterName = "vulkanContrast";
                break;
            }
        }
        prefixProperties(properties,
                         {QStringLiteral("lift_r"),
                          QStringLiteral("lift_g"),
                          QStringLiteral("lift_b"),
                          QStringLiteral("gamma_r"),
                          QStringLiteral("gamma_g"),
                          QStringLiteral("gamma_b"),
                          QStringLiteral("gain_r"),
                          QStringLiteral("gain_g"),
                          QStringLiteral("gain_b")},
                         QStringLiteral("param."));
    } else if (mlt_service == "movit.mirror") {
        new_mlt_service = "avfilter.hflip_vulkan";
    } else if (mlt_service == "movit.opacity") {
        new_mlt_service = "placebo.movit.opacity";
        bool isMovitOpacity = false;
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty) {
                if (p.second == "fadeInMovit") {
                    newFilterName = "fadeInVulkan";
                } else if (p.second == "fadeOutMovit") {
                    newFilterName = "fadeOutVulkan";
                } else if (p.second == "movitOpacity") {
                    newFilterName = "placeboOpacity";
                    isMovitOpacity = true;
                } else if (p.second == "movitBrightness") {
                    newFilterName = "vulkanBrightness";
                }
                break;
            }
        }
        if (isMovitOpacity) {
            properties.removeIf([](const auto &prop) { return prop.first == "alpha"; });
            prefixProperties(properties, {QStringLiteral("opacity")}, QStringLiteral("param."));
        } else {
            prefixProperties(properties,
                             {QStringLiteral("opacity"), QStringLiteral("alpha")},
                             QStringLiteral("param."));
        }
    } else if (mlt_service == "movit.rect") {
        new_mlt_service = "placebo.rect";
        newFilterName = "vulkanSizePosition";
    } else if (mlt_service == "affine") {
        bool isAffineSizePosition = false;
        bool canConvert = true;
        for (const auto &p : properties) {
            if (p.first == kShotcutFilterProperty) {
                isAffineSizePosition = (p.second == "affineSizePosition");
            } else if (p.first == "background") {
                if (!p.second.isEmpty() && p.second != "color:#00000000"
                    && p.second != "colour:#00000000" && p.second != "color:0"
                    && p.second != "colour:0" && p.second != "color:0x00000000"
                    && p.second != "colour:0x00000000")
                    canConvert = false;
            } else if (p.first == "transition.geometry" || p.first == "transition.fix_rotate_y"
                       || p.first == "transition.fix_rotate_z" || p.first == "transition.rotate_x"
                       || p.first == "transition.rotate_y" || p.first == "transition.rotate_z"
                       || p.first == "transition.fix_shear_x" || p.first == "transition.fix_shear_y"
                       || p.first == "transition.fix_shear_z" || p.first == "transition.scale_x"
                       || p.first == "transition.scale_y") {
                canConvert = false;
            }
        }
        if (isAffineSizePosition && canConvert) {
            new_mlt_service = "placebo.rect";
            newFilterName = "vulkanSizePosition";
            properties.removeIf([](const auto &prop) {
                return prop.first == "background" || prop.first == "transition.threads"
                       || prop.first == "transition.b_alpha";
            });
            for (auto &p : properties) {
                if (p.first == "transition.fill")
                    p.first = "fill";
                else if (p.first == "transition.distort")
                    p.first = "distort";
                else if (p.first == "transition.rect")
                    p.first = "rect";
                else if (p.first == "transition.valign")
                    p.first = "valign";
                else if (p.first == "transition.halign")
                    p.first = "halign";
                else if (p.first == "transition.fix_rotate_x")
                    p.first = "rotate";
            }
        }
    } else if (mlt_service == "movit.saturation") {
        new_mlt_service = "placebo.movit.saturation";
        prefixProperties(properties, {QStringLiteral("saturation")}, QStringLiteral("param."));
    } else if (mlt_service == "movit.sharpen") {
        new_mlt_service = "placebo.movit.sharpen";
        prefixProperties(properties,
                         {QStringLiteral("matrix_size"),
                          QStringLiteral("circle_radius"),
                          QStringLiteral("gaussian_radius"),
                          QStringLiteral("correlation"),
                          QStringLiteral("noise")},
                         QStringLiteral("param."));
    } else if (mlt_service == "movit.vignette") {
        new_mlt_service = "placebo.movit.vignette";
        prefixProperties(properties,
                         {QStringLiteral("radius"), QStringLiteral("inner_radius")},
                         QStringLiteral("param."));
    } else if (mlt_service == "movit.white_balance") {
        new_mlt_service = "placebo.movit.white_balance";
        prefixProperties(properties,
                         {QStringLiteral("neutral_color"), QStringLiteral("color_temperature")},
                         QStringLiteral("param."));
    } else if (mlt_service == "frei0r.bluescreen0r") {
        new_mlt_service = "placebo.frei0r.bluescreen0r";
        remapBluescreen0rProperties(properties, QString(), true);
    } else if (mlt_service == "qtcrop") {
        bool isCircle = false;
        bool isEllipse = false;
        for (const auto &p : properties) {
            if (p.first == "circle" && p.second == "1")
                isCircle = true;
            if (p.first == "radius") {
                bool ok = false;
                const double radius = p.second.toDouble(&ok);
                if ((ok && radius < 0.0) || p.second.contains(QLatin1String("=-")))
                    isEllipse = true;
            }
        }
        isEllipse = isEllipse && isCircle;
        new_mlt_service = "placebo.matte";
        newFilterName = isCircle ? "vulkanCropCircle" : "vulkanCropRectangle";
        properties.removeIf([](const auto &prop) { return prop.first == "circle"; });
        for (auto &p : properties) {
            if (p.first == "inside")
                p.first = "invert";
            else if (isEllipse && p.first == "radius")
                p.second = QStringLiteral("0");
        }
        const char *shape = "rectangle";
        if (isEllipse)
            shape = "ellipse";
        else if (isCircle)
            shape = "circle";
        properties << MltProperty("shape", shape);
        properties << MltProperty("operation", "fill");
    } else if (mlt_service == "mask_start") {
        QString innerFilter;
        for (const auto &p : properties) {
            if (p.first == "filter") {
                innerFilter = p.second;
                break;
            }
        }
        if (innerFilter == "shape") {
            bool isGlaxnimate = false;
            bool hasInvertMask = false;
            QString legacyReverse;
            for (auto &p : properties) {
                if (p.first == "filter") {
                    p.second = "placebo.source_matte";
                } else if (p.first == "filter.alpha_operation") {
                    p.first = "filter.operation";
                } else if (p.first == "filter.invert_mask") {
                    hasInvertMask = true;
                } else if (p.first == "filter.reverse") {
                    legacyReverse = p.second;
                } else if (p.first == kShotcutFilterProperty) {
                    if (p.second == "maskGlaxnimate") {
                        p.second = "vulkanMaskGlaxnimate";
                        isGlaxnimate = true;
                    } else if (p.second == "maskFromFile") {
                        p.second = "vulkanMaskFromFile";
                    }
                }
            }
            properties.removeIf([](const auto &prop) {
                return prop.first == "filter.audio_match" || prop.first == "filter.reverse";
            });
            if (!hasInvertMask && !legacyReverse.isEmpty())
                properties << MltProperty("filter.invert_mask", legacyReverse);
            bool hasFilterProp = false;
            for (const auto &p : properties) {
                if (p.first == kShotcutFilterProperty) {
                    hasFilterProp = true;
                    break;
                }
            }
            if (!hasFilterProp)
                properties << MltProperty(kShotcutFilterProperty,
                                          isGlaxnimate ? "vulkanMaskGlaxnimate"
                                                       : "vulkanMaskFromFile");
            m_isConverted = true;
        } else if (innerFilter == "frei0r.alphaspot") {
            QString shape = "rectangle";
            QString operation = "overwrite";
            QString rect = "40%/40%:20%x20%";
            QString softness = "0.2";
            QString rotation = "0";
            bool rotationWasAnimated = false;
            for (const auto &p : properties) {
                if (p.first == "filter.0") {
                    int idx = qRound(p.second.toDouble() * 3.0);
                    if (idx == 1)
                        shape = "ellipse";
                    else if (idx == 2)
                        shape = "triangle";
                    else if (idx == 3)
                        shape = "diamond";
                } else if (p.first == "filter.9") {
                    int idx = qRound(p.second.toDouble() * 4.0);
                    if (idx == 1)
                        operation = "maximum";
                    else if (idx == 2)
                        operation = "minimum";
                    else if (idx == 3)
                        operation = "add";
                    else if (idx == 4)
                        operation = "subtract";
                } else if (p.first == "shotcut:rect") {
                    rect = p.second;
                } else if (p.first == "filter.6") {
                    softness = p.second;
                } else if (p.first == "filter.5") {
                    bool ok = false;
                    double v = p.second.toDouble(&ok);
                    if (ok)
                        rotation = QString::number((v - 0.5) * 360.0);
                    else
                        rotationWasAnimated = true;
                }
            }
            for (auto &p : properties) {
                if (p.first == "filter")
                    p.second = "placebo.matte";
            }
            properties.removeIf([rotationWasAnimated](const auto &prop) {
                return prop.first == "filter.0" || prop.first == "filter.1"
                       || prop.first == "filter.2" || prop.first == "filter.3"
                       || prop.first == "filter.4" || prop.first == "filter.5"
                       || prop.first == "filter.6" || prop.first == "filter.7"
                       || prop.first == "filter.8" || prop.first == "filter.9"
                       || prop.first == "shotcut:rect"
                       || (rotationWasAnimated
                           && (prop.first == kShotcutAnimInProperty
                               || prop.first == kShotcutAnimOutProperty))
                       || (prop.first == kShotcutFilterProperty && prop.second == "maskSimpleShape");
            });
            properties << MltProperty(kShotcutFilterProperty, "vulkanMaskSimpleShape");
            properties << MltProperty("filter.shape", shape);
            properties << MltProperty("filter.operation", operation);
            properties << MltProperty("filter.rect", rect);
            properties << MltProperty("filter.rotation", rotation);
            properties << MltProperty("filter.softness", softness);
            properties << MltProperty("filter.radius", "0");
            properties << MltProperty("filter.invert", "0");
            m_isConverted = true;
        } else if (innerFilter == "frei0r.bluescreen0r") {
            convertMaskBluescreen0r(properties, true);
            m_isConverted = true;
        }
    } else if (mlt_service == "mask_apply") {
        bool updatedTransition = false;
        bool hasTransition = false;
        bool isPlaceboBlend = false;
        for (auto &p : properties) {
            if (p.first == "transition") {
                hasTransition = true;
                if (p.second != "placebo.blend") {
                    p.second = "placebo.blend";
                    updatedTransition = true;
                }
                isPlaceboBlend = true;
                break;
            }
        }
        if (!hasTransition) {
            properties << MltProperty("transition", "placebo.blend");
            updatedTransition = true;
            isPlaceboBlend = true;
        }
        if (updatedTransition || isPlaceboBlend) {
            bool hasFilterProp = false;
            bool updatedFilterProp = false;
            for (auto &p : properties) {
                if (p.first == kShotcutFilterProperty) {
                    hasFilterProp = true;
                    if (p.second != "vulkanMaskApply") {
                        p.second = "vulkanMaskApply";
                        updatedFilterProp = true;
                    }
                    break;
                }
            }
            if (!hasFilterProp) {
                properties << MltProperty(kShotcutFilterProperty, "vulkanMaskApply");
                updatedFilterProp = true;
            }
            if (updatedTransition) {
                properties.removeIf(
                    [](const auto &prop) { return prop.first == "transition.threads"; });
            }
            if (updatedTransition || updatedFilterProp)
                m_isConverted = true;
        }
    } else if (mlt_service == "avfilter.deband") {
        new_mlt_service = "placebo.render";
        newFilterName = "vulkanDeband";
        properties.removeIf([](const auto &prop) {
            return prop.first.startsWith("av.") || prop.first == "ui.link";
        });
        properties << MltProperty("deband", "1");
        properties << MltProperty("deband_iterations", "1");
        properties << MltProperty("dithering", "blue");
    } else {
        properties.removeIf([](const auto &prop) { return prop.first.startsWith("movit."); });
    }
    applyServiceReplacement(mlt_service, new_mlt_service, properties, newFilterName, m_isConverted);
}

void MltXmlChecker::replaceVulkanWithMovit(QString &mlt_service, QVector<MltProperty> &properties)
{
    auto new_mlt_service = mlt_service;
    QString newFilterName;
    if (mlt_service == "placebo.luma_mix") {
        new_mlt_service = "movit.luma_mix";
    } else if (mlt_service == "placebo.blend") {
        new_mlt_service = "movit.overlay";
        for (auto &p : properties) {
            if (p.first == "mode") {
                p.first = "compositing";
                break;
            }
        }
    } else if (mlt_service == "placebo.blend_mode") {
        new_mlt_service = "movit.overlay_mode";
        newFilterName = "movitBlendMode";
    } else if (mlt_service == "placebo.movit.blur") {
        new_mlt_service = "movit.blur";
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "crop") {
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty && p.second == "placebo.crop") {
                p.second = "movit.crop";
                m_isConverted = true;
                break;
            }
        }
    } else if (mlt_service == "placebo.movit.diffusion") {
        new_mlt_service = "movit.diffusion";
        for (auto &p : properties) {
            if (p.first == "param.mix_amount") {
                p.first = "mix";
            }
        }
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "avfilter.vflip_vulkan") {
        new_mlt_service = "movit.flip";
    } else if (mlt_service == "placebo.movit.glow") {
        new_mlt_service = "movit.glow";
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "placebo.movit.lift_gamma_gain") {
        new_mlt_service = "movit.lift_gamma_gain";
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty && p.second == "vulkanContrast") {
                newFilterName = "movitContrast";
                break;
            }
        }
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "avfilter.hflip_vulkan") {
        new_mlt_service = "movit.mirror";
    } else if (mlt_service == "placebo.movit.opacity") {
        new_mlt_service = "movit.opacity";
        bool isPlaceboOpacity = false;
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty) {
                if (p.second == "fadeInVulkan") {
                    newFilterName = "fadeInMovit";
                } else if (p.second == "fadeOutVulkan") {
                    newFilterName = "fadeOutMovit";
                } else if (p.second == "placeboOpacity") {
                    newFilterName = "movitOpacity";
                    isPlaceboOpacity = true;
                } else if (p.second == "vulkanBrightness") {
                    newFilterName = "movitBrightness";
                }
                break;
            }
        }
        stripPropertyPrefix(properties, QStringLiteral("param."));
        if (isPlaceboOpacity) {
            QString opacityValue;
            bool hasAlpha = false;
            for (const auto &p : properties) {
                if (p.first == "opacity")
                    opacityValue = p.second;
                else if (p.first == "alpha")
                    hasAlpha = true;
            }
            if (!hasAlpha && !opacityValue.isEmpty())
                properties << MltProperty("alpha", opacityValue);
        }
    } else if (mlt_service == "placebo.rect") {
        new_mlt_service = "movit.rect";
        newFilterName = "movitSizePosition";
    } else if (mlt_service == "placebo.movit.saturation") {
        new_mlt_service = "movit.saturation";
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "placebo.movit.sharpen") {
        new_mlt_service = "movit.sharpen";
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "placebo.movit.vignette") {
        new_mlt_service = "movit.vignette";
        properties.removeIf([](const auto &prop) { return prop.first == "param.channels"; });
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "placebo.movit.white_balance") {
        new_mlt_service = "movit.white_balance";
        stripPropertyPrefix(properties, QStringLiteral("param."));
    } else if (mlt_service == "placebo.frei0r.bluescreen0r") {
        new_mlt_service = "frei0r.bluescreen0r";
        remapBluescreen0rProperties(properties, QString(), false);
    } else if (mlt_service == "avfilter.avgblur_vulkan") {
        new_mlt_service = "box_blur";
        properties.removeIf([](const auto &prop) { return prop.first == "av.planes"; });
        for (auto &p : properties) {
            if (p.first == "av.sizeX") {
                p.first = "hradius";
            } else if (p.first == "av.sizeY") {
                p.first = "vradius";
            }
        }
    } else if (mlt_service == "placebo.lut3d") {
        new_mlt_service = "avfilter.lut3d";
        properties.removeIf(
            [](const auto &prop) { return prop.first == "lut_type" || prop.first == "intensity"; });
        for (auto &p : properties) {
            if (p.first == "resource") {
                p.first = "av.file";
                break;
            }
        }
        properties << MltProperty("av.interp", "tetrahedral");
    } else if (mlt_service == "placebo.render") {
        new_mlt_service = "avfilter.deband";
        newFilterName = "deband";
        properties.removeIf([](const auto &prop) {
            return prop.first == "preset" || prop.first == "upscaler" || prop.first == "downscaler"
                   || prop.first == "deband" || prop.first == "deband_iterations"
                   || prop.first == "dithering" || prop.first == "tonemapping";
        });
        properties << MltProperty("av.1thr", "0.0100294");
        properties << MltProperty("av.2thr", "0.0100294");
        properties << MltProperty("av.3thr", "0.0100294");
        properties << MltProperty("av.4thr", "0.0100294");
        properties << MltProperty("ui.link", "1");
        properties << MltProperty("av.range", "23");
        properties << MltProperty("av.direction", "6.28319");
        properties << MltProperty("av.blur", "1");
        properties << MltProperty("av.coupling", "0");
    } else if (mlt_service == "mask_apply") {
        bool updatedTransition = false;
        for (auto &p : properties) {
            if (p.first == "transition" && p.second == "placebo.blend") {
                p.second = "qtblend";
                updatedTransition = true;
                break;
            }
        }
        if (updatedTransition) {
            properties.removeIf([](const auto &prop) {
                return (prop.first == kShotcutFilterProperty && prop.second == "vulkanMaskApply")
                       || (prop.first == "mlt_image_format"
                           && (prop.second == "private" || prop.second == "vulkan"));
            });
            m_isConverted = true;
        }
    } else if (mlt_service == "placebo.matte") {
        bool isCircle = false;
        bool isEllipse = false;
        for (const auto &p : properties) {
            if (p.first == "shape" && p.second == "circle")
                isCircle = true;
            else if (p.first == "shape" && p.second == "ellipse") {
                isCircle = true;
                isEllipse = true;
            }
        }
        new_mlt_service = "qtcrop";
        newFilterName = isCircle ? "cropCircle" : "cropRectangle";
        properties.removeIf([](const auto &prop) {
            return prop.first == "shape" || prop.first == "operation" || prop.first == "rotation"
                   || prop.first == "softness"
                   || (prop.first == "mlt_image_format"
                       && (prop.second == "private" || prop.second == "vulkan"));
        });
        bool hasRadius = false;
        for (auto &p : properties) {
            if (p.first == "invert")
                p.first = "inside";
            else if (p.first == "radius") {
                hasRadius = true;
                if (isEllipse)
                    p.second = QStringLiteral("-1");
            }
        }
        if (isEllipse && !hasRadius)
            properties << MltProperty("radius", "-1");
        properties << MltProperty("circle", isCircle ? "1" : "0");
    } else if (mlt_service == "mask_start") {
        QString innerFilter;
        for (const auto &p : properties) {
            if (p.first == "filter") {
                innerFilter = p.second;
                break;
            }
        }
        if (innerFilter == "placebo.source_matte") {
            for (auto &p : properties) {
                if (p.first == "filter") {
                    p.second = "shape";
                } else if (p.first == "filter.operation") {
                    p.first = "filter.alpha_operation";
                } else if (p.first == kShotcutFilterProperty) {
                    if (p.second == "vulkanMaskGlaxnimate")
                        p.second = "maskGlaxnimate";
                    else if (p.second == "vulkanMaskFromFile")
                        p.second = "maskFromFile";
                }
            }
            properties.removeIf([](const auto &prop) {
                return prop.first == "mlt_image_format"
                       && (prop.second == "private" || prop.second == "vulkan");
            });
            m_isConverted = true;
        } else if (innerFilter == "placebo.matte") {
            QString shapeVal = "0";
            QString opVal = "0";
            QString softVal = "0.2";
            QString rotVal = "0.5";
            QString rectVal = "40%/40%:20%x20%";
            for (const auto &p : properties) {
                if (p.first == "filter.shape") {
                    if (p.second == "ellipse" || p.second == "circle"
                        || p.second == "radial_gradient")
                        shapeVal = QString::number(1.0 / 3.0);
                    else if (p.second == "triangle")
                        shapeVal = QString::number(2.0 / 3.0);
                    else if (p.second == "diamond")
                        shapeVal = "1";
                } else if (p.first == "filter.operation") {
                    if (p.second == "maximum")
                        opVal = "0.25";
                    else if (p.second == "minimum")
                        opVal = "0.5";
                    else if (p.second == "add")
                        opVal = "0.75";
                    else if (p.second == "subtract")
                        opVal = "1";
                } else if (p.first == "filter.softness") {
                    bool ok = false;
                    p.second.toDouble(&ok);
                    if (ok)
                        softVal = p.second;
                } else if (p.first == "filter.rotation") {
                    bool ok = false;
                    double deg = p.second.toDouble(&ok);
                    if (ok)
                        rotVal = QString::number(0.5 + deg / 360.0);
                } else if (p.first == "filter.rect") {
                    rectVal = p.second;
                }
            }
            for (auto &p : properties) {
                if (p.first == "filter") {
                    p.second = "frei0r.alphaspot";
                    break;
                }
            }
            properties.removeIf([](const auto &prop) {
                return prop.first == "filter.shape" || prop.first == "filter.operation"
                       || prop.first == "filter.rect" || prop.first == "filter.rotation"
                       || prop.first == "filter.softness" || prop.first == "filter.radius"
                       || prop.first == "filter.invert" || prop.first == "filter.color"
                       || prop.first == kShotcutAnimInProperty
                       || prop.first == kShotcutAnimOutProperty
                       || (prop.first == kShotcutFilterProperty
                           && (prop.second == "vulkanMaskSimpleShape"
                               || prop.second == "maskGradient"))
                       || (prop.first == "mlt_image_format"
                           && (prop.second == "private" || prop.second == "vulkan"));
            });
            QString cx = "0.5";
            QString cy = "0.5";
            QString hw = "0.1";
            QString hh = "0.1";
            static const QRegularExpression pctRectRe(
                R"(^\s*([+-]?\d+(?:\.\d+)?)%/([+-]?\d+(?:\.\d+)?)%:([+-]?\d+(?:\.\d+)?)%x([+-]?\d+(?:\.\d+)?)%\s*$)");
            auto match = pctRectRe.match(rectVal);
            if (match.hasMatch()) {
                double rx = match.captured(1).toDouble() / 100.0;
                double ry = match.captured(2).toDouble() / 100.0;
                double rw = match.captured(3).toDouble() / 100.0;
                double rh = match.captured(4).toDouble() / 100.0;
                cx = QString::number(rx + rw * 0.5);
                cy = QString::number(ry + rh * 0.5);
                hw = QString::number(rw * 0.5);
                hh = QString::number(rh * 0.5);
            } else {
                rectVal = "40%/40%:20%x20%";
            }
            properties << MltProperty(kShotcutFilterProperty, "maskSimpleShape");
            properties << MltProperty("filter.0", shapeVal);
            properties << MltProperty("filter.1", cx);
            properties << MltProperty("filter.2", cy);
            properties << MltProperty("filter.3", hw);
            properties << MltProperty("filter.4", hh);
            properties << MltProperty("filter.5", rotVal);
            properties << MltProperty("filter.6", softVal);
            properties << MltProperty("filter.9", opVal);
            properties << MltProperty("shotcut:rect", rectVal);
            m_isConverted = true;
        } else if (innerFilter == "placebo.frei0r.bluescreen0r") {
            convertMaskBluescreen0r(properties, false);
            m_isConverted = true;
        }
    } else if (mlt_service == "placebo.garamond13.unsharp_mask") {
        properties.removeIf([](const auto &prop) { return prop.first.startsWith("param."); });
        if (Settings.isMovit()) {
            new_mlt_service = "movit.sharpen";
        } else {
            new_mlt_service = "frei0r.sharpness";
            properties << MltProperty("0", "0.5");
            properties << MltProperty("1", "0.5");
        }
    }
    applyServiceReplacement(mlt_service, new_mlt_service, properties, newFilterName, m_isConverted);
}

void MltXmlChecker::replaceMovitWithCpu(QString &mlt_service, QVector<MltProperty> &properties)
{
    auto new_mlt_service = mlt_service;
    QString newFilterName;
    if (mlt_service == "movit.blur") {
        new_mlt_service = "avfilter.gblur";
        newFilterName = "blur_gaussian_av";
        for (auto &p : properties) {
            if (p.first == "radius") {
                p.first = "av.sigma";
                properties << MltProperty("av.sigmaV", p.second);
                break;
            }
        }
    } else if (mlt_service == "crop") {
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty
                && (p.second == "movit.crop" || p.second == "placebo.crop")) {
                properties.removeOne(p);
                m_isConverted = true;
                break;
            }
        }
    } else if (mlt_service == "movit.diffusion") {
        new_mlt_service = "avfilter.smartblur";
        // not really convertible, but replace with smartblur's defaults
        for (auto &p : properties) {
            if (p.first == "radius") {
                p.first = "av.luma_radius";
                p.second = "2.5";
            } else if (p.first == "mix") {
                p.first = "av.luma_strength";
                p.second = "0.5";
            }
        }
        properties << MltProperty("av.chroma_radius", "2.5");
        properties << MltProperty("av.chroma_strength", "0.5");
        properties << MltProperty("av.luma_threshold", "3");
        properties << MltProperty("av.chroma_threshold", "3");
    } else if (mlt_service == "movit.flip") {
        new_mlt_service = "avfilter.vflip";
    } else if (mlt_service == "movit.glow") {
        new_mlt_service = "frei0r.glow";
        for (auto &p : properties) {
            if (p.first == "radius") {
                p.first = "0";
                p.second = QString::number(p.second.toFloat() / 100.0);
                break;
            }
        }
    } else if (mlt_service == "movit.lift_gamma_gain") {
        new_mlt_service = "lift_gamma_gain";
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty && p.second == "movitContrast") {
                newFilterName = "contrast";
                break;
            }
        }
    } else if (mlt_service == "movit.luma_mix") {
        new_mlt_service = "luma";
    } else if (mlt_service == "movit.mirror") {
        new_mlt_service = "avfilter.hflip";
    } else if (mlt_service == "movit.opacity") {
        new_mlt_service = "brightness";
        QString alpha;
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty) {
                if (p.second == "fadeInMovit" || p.second == "fadeOutMovit") {
                    newFilterName = p.second;
                    newFilterName.replace("Movit", "Brightness");
                    for (auto &p2 : properties) {
                        if (p2.first == "alpha") {
                            alpha = p2.second;
                            if (alpha == "-1")
                                p2.first = "level";
                            p2.second = "1";
                            break;
                        }
                    }
                } else if (p.second == "movitOpacity") {
                    newFilterName = "brightnessOpacity";
                } else {
                    // Brightness filter, cause "opacity" to be converted to "level" below
                    alpha = "1";
                }
                break;
            }
        }
        if (alpha == "-1") {
            // Fade opacity
            for (auto &p : properties) {
                if (p.first == "opacity") {
                    p.first = "alpha";
                    break;
                }
            }
        } else if (!alpha.isEmpty()) {
            // Fade with black
            for (auto &p : properties) {
                if (p.first == "opacity") {
                    p.first = "level";
                    break;
                }
            }
        }
    } else if (mlt_service == "movit.overlay") {
        new_mlt_service = "qtblend";
    } else if (mlt_service == "movit.overlay_mode") {
        new_mlt_service = "qtblend_mode";
        newFilterName = "qtBlendMode";
    } else if (mlt_service == "movit.rect") {
        new_mlt_service = "affine";
        newFilterName = "affineSizePosition";
        for (auto &p : properties) {
            if (p.first == "fill" || p.first == "distort" || p.first == "rect"
                || p.first == "valign" || p.first == "halign")
                p.first.prepend("transition.");
            else if (p.first == "rotate")
                p.first = "transition.fix_rotate_x";
        }
    } else if (mlt_service == "movit.saturation") {
        new_mlt_service = "frei0r.saturat0r";
        for (auto &p : properties) {
            if (p.first == "saturation") {
                p.first = "0";
                p.second = QString::number(p.second.toFloat() / 3.0 * 0.375);
                break;
            }
        }
    } else if (mlt_service == "movit.sharpen") {
        new_mlt_service = "frei0r.sharpness";
        // not really convertible; setting to frei0r filter's default values
        for (auto &p : properties) {
            if (p.first == "circle_radius") {
                p.first = "0";
                p.second = "0.5";
            } else if (p.first == "gaussian_radius") {
                p.first = "1";
                p.second = "0.5";
            }
        }
    } else if (mlt_service == "movit.vignette") {
        new_mlt_service = "vignette";
        // not really convertible; setting to frei0r filter's default values
        for (auto &p : properties) {
            if (p.first == "radius") {
                p.first = "0";
                p.second = "0.5";
            } else if (p.first == "inner_radius") {
                p.first = "1";
                p.second = "0.5";
            }
        }
    } else if (mlt_service == "movit.white_balance") {
        new_mlt_service = "frei0r.colgate";
        for (auto &p : properties) {
            if (p.first == "neutral_color") {
                p.first = "0";
            } else if (p.first == "color_temperature") {
                p.first = "1";
                p.second = QString::number(p.second.toFloat() / 15000.0);
            }
        }
    } else {
        properties.removeIf([](const auto &prop) { return prop.first.startsWith("movit."); });
    }
    applyServiceReplacement(mlt_service, new_mlt_service, properties, newFilterName, m_isConverted);
}

void MltXmlChecker::checkLumaAlphaOver(const QString &mlt_service,
                                       QVector<MltXmlChecker::MltProperty> &properties)
{
    if (mlt_service == "luma") {
        bool found = false;
        for (auto &p : properties) {
            if (p.first == "alpha_over") {
                found = true;
            }
        }
        if (!found) {
            properties << MltProperty("alpha_over", "1");
            m_isUpdated = true;
        }
    }
}

void MltXmlChecker::replaceWebVfxCropFilters(QString &mlt_service,
                                             QVector<MltXmlChecker::MltProperty> &properties)
{
    if (mlt_service == "webvfx") {
        auto isCrop = false;
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty && p.second == "webvfxCircularFrame") {
                p.second = "cropCircle";
                properties << MltProperty("circle", "1");
                m_isUpdated = isCrop = true;
                break;
            }
            if (p.first == kShotcutFilterProperty && p.second == "webvfxClip") {
                p.second = "cropRectangle";
                m_isUpdated = isCrop = true;
                break;
            }
        }
        if (isCrop) {
            mlt_service = "qtcrop";
            for (auto &p : properties) {
                if (p.first == "resource") {
                    properties.removeOne(p);
                    break;
                }
            }
            for (auto &p : properties) {
                if (p.first == "mlt_service") {
                    p.second = "qtcrop";
                    break;
                }
            }
        }
    }
}

void MltXmlChecker::replaceWebVfxChoppyFilter(QString &mlt_service,
                                              QVector<MltXmlChecker::MltProperty> &properties)
{
    if (mlt_service == "webvfx") {
        auto isChoppy = false;
        QString shotcutFilter;
        for (auto &p : properties) {
            if (p.first == kShotcutFilterProperty) {
                shotcutFilter = p.second;
                if (p.second == "webvfxChoppy") {
                    properties.removeOne(p);
                    m_isUpdated = isChoppy = true;
                    break;
                }
            }
        }
        if (isChoppy) {
            mlt_service = "choppy";
            for (auto &p : properties) {
                if (p.first == "resource") {
                    properties.removeOne(p);
                    break;
                }
            }
            for (auto &p : properties) {
                if (p.first == "mlt_service") {
                    p.second = "choppy";
                    break;
                }
            }
        } else if (shotcutFilter.isEmpty()) {
            mlt_service = "qtext";
            m_isUpdated = true;
            for (auto &p : properties) {
                if (p.first == "resource") {
                    auto pathName = p.second;
                    auto plain = QLatin1String("plain:");
                    if (pathName.startsWith(plain)) {
                        pathName = pathName.mid(plain.size());
                    }
                    if (QFileInfo(pathName).isRelative()) {
                        QDir projectDir(QFileInfo(m_tempFile->fileName()).dir());
                        pathName = projectDir.filePath(pathName);
                    }
                    QFile file(pathName);
                    if (file.open(QIODevice::ReadOnly)) {
                        p.first = "html";
                        p.second = QString::fromUtf8(file.readAll());
                    }
                    break;
                }
            }
            for (auto &p : properties) {
                if (p.first == "mlt_service") {
                    p.second = "qtext";
                    break;
                }
            }
            properties << MltProperty(kShotcutFilterProperty, "richText");
        }
    }
}

void MltXmlChecker::checkForProxy(const QString &mlt_service,
                                  QVector<MltXmlChecker::MltProperty> &properties)
{
    bool isTimewarp = mlt_service == "timewarp";
    if (mlt_service.startsWith("avformat") || isTimewarp) {
        QString resource;
        QString hash;
        QString speed = "1";
        for (auto &p : properties) {
            if ((!isTimewarp && p.first == "resource") || p.first == "warp_resource") {
                QFileInfo info(p.second);
                if (info.isRelative())
                    info.setFile(m_fileInfo.canonicalPath(), p.second);
                resource = info.filePath();
            } else if (p.first == kShotcutHashProperty) {
                hash = p.second;
            } else if (p.first == "warp_speed") {
                speed = p.second;
            } else if (p.first == kDisableProxyProperty && p.second == "1") {
                return;
            }
        }

        const QDir projectDir(QFileInfo(m_tempFile->fileName()).dir());
        QString proxyPath
            = ProxyManager::hashProxyFilePath(hash + ProxyManager::videoFilenameExtension(),
                                              projectDir);
        const bool isHashProxy = !proxyPath.isEmpty();
        if (proxyPath.isEmpty())
            proxyPath = ProxyManager::existingExternalProxy(resource);
        if (!proxyPath.isEmpty()) {
            if (isHashProxy)
                ::utime(proxyPath.toUtf8().constData(), nullptr);
            for (auto &p : properties) {
                if (p.first == "resource") {
                    p.second = proxyPath;
                    if (isTimewarp) {
                        p.second = QStringLiteral("%1:%2").arg(speed, p.second);
                    }
                    break;
                }
            }
            properties << MltProperty(kIsProxyProperty, "1");
            properties << MltProperty(kMetaProxyProperty, "1");
            properties << MltProperty(kOriginalResourceProperty, resource);
            m_resource.notProxyMeta = !m_resource.isProxy;
            m_isUpdated = true;
        }
    } else if ((mlt_service == "qimage" || mlt_service == "pixbuf")
               && !properties.contains(MltProperty(kShotcutSequenceProperty, "1"))) {
        QString resource;
        QString hash;
        for (auto &p : properties) {
            if (p.first == "resource") {
                QFileInfo info(p.second);
                if (info.isRelative())
                    info.setFile(m_fileInfo.canonicalPath(), p.second);
                resource = info.filePath();
            } else if (p.first == kShotcutHashProperty) {
                hash = p.second;
            } else if (p.first == kDisableProxyProperty && p.second == "1") {
                return;
            }
        }
        const auto proxyPath
            = ProxyManager::hashProxyFilePath(hash + ProxyManager::imageFilenameExtension(),
                                              QFileInfo(m_tempFile->fileName()).dir());
        if (!proxyPath.isEmpty()) {
            ::utime(proxyPath.toUtf8().constData(), nullptr);
            for (auto &p : properties) {
                if (p.first == "resource") {
                    p.second = proxyPath;
                    break;
                }
            }
            properties << MltProperty(kIsProxyProperty, "1");
            properties << MltProperty(kMetaProxyProperty, "1");
            properties << MltProperty(kOriginalResourceProperty, resource);
            m_resource.notProxyMeta = !m_resource.isProxy;
            m_isUpdated = true;
        }
    }
}

bool MltXmlChecker::checkMltVersion()
{
    if (m_mltVersion.majorVersion() > 7) {
        return false;
    }
    return true;
}
