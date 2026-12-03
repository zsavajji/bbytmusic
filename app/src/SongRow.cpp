#include "SongRow.h"

#include <bb/cascades/Color>
#include <bb/cascades/HorizontalAlignment>
#include <bb/cascades/ImageViewLoadEffect>
#include <bb/cascades/LayoutOrientation>
#include <bb/cascades/ScalingMethod>
#include <bb/cascades/StackLayout>
#include <bb/cascades/StackLayoutProperties>
#include <bb/cascades/TextFormat>
#include <bb/cascades/TextStyle>
#include <bb/cascades/UIConfig>
#include <bb/cascades/VerticalAlignment>
#include <QUrl>

using namespace bb::cascades;

namespace {

const float kCover = 9.75f;   // du: the cover's side and the row's least height

void quota(Control *control, float share)
{
    StackLayoutProperties *p = new StackLayoutProperties();
    p->setSpaceQuota(share);
    control->setLayoutProperties(p);
}

StackLayout *across()
{
    StackLayout *layout = new StackLayout();
    layout->setOrientation(LayoutOrientation::LeftToRight);
    return layout;
}

void tint(Label *label, unsigned int rgb)
{
    label->textStyle()->setColor(Color::fromARGB(0xff000000u | rgb));
}

}

SongRow::SongRow(Container *parent)
    : CustomControl(parent)
    , m_title()
    , m_offline(false)
    , m_format(TextFormat::Auto)
    , m_imageShown(true)
    , m_pressed(false)
    , m_sized(false)
{
    // A list item is as wide as its content unless it fills.
    setHorizontalAlignment(HorizontalAlignment::Fill);
    Container *root = new Container();
    root->setHorizontalAlignment(HorizontalAlignment::Fill);

    m_content = new Container();
    m_content->setLayout(across());
    m_content->setHorizontalAlignment(HorizontalAlignment::Fill);

    m_cover = new ImageView();
    m_cover->setScalingMethod(ScalingMethod::AspectFill);
    m_cover->setLoadEffect(ImageViewLoadEffect::None);
    m_cover->setVerticalAlignment(VerticalAlignment::Center);

    m_column = new Container();
    quota(m_column, 1);
    m_column->setVerticalAlignment(VerticalAlignment::Center);

    Container *line = new Container();
    line->setLayout(across());
    line->setHorizontalAlignment(HorizontalAlignment::Fill);
    m_titleLabel = new Label();
    quota(m_titleLabel, 1);
    m_titleLabel->setVerticalAlignment(VerticalAlignment::Center);
    tint(m_titleLabel, 0xf0f0f0);
    m_offlineIcon = new ImageView();
    m_offlineIcon->setImageSource(QUrl("asset:///images/ic_offline.png"));
    m_offlineIcon->setOpacity(0.6f);
    m_offlineIcon->setVerticalAlignment(VerticalAlignment::Center);
    m_offlineIcon->setVisible(false);
    m_statusLabel = new Label();
    m_statusLabel->setVerticalAlignment(VerticalAlignment::Center);
    m_statusLabel->setVisible(false);
    tint(m_statusLabel, 0x969696);
    line->add(m_titleLabel);
    line->add(m_offlineIcon);
    line->add(m_statusLabel);

    m_descriptionLabel = new Label();
    m_descriptionLabel->setTopMargin(0);
    m_descriptionLabel->setVisible(false);
    tint(m_descriptionLabel, 0x969696);

    m_column->add(line);
    m_column->add(m_descriptionLabel);
    m_content->add(m_cover);
    m_content->add(m_column);

    // The stock divider: 2 px of (38,38,38).
    Container *divider = new Container();
    divider->setHorizontalAlignment(HorizontalAlignment::Fill);
    divider->setPreferredHeight(2);
    divider->setMinHeight(2);
    divider->setMaxHeight(2);
    divider->setBackground(Color::fromARGB(0xff262626u));

    root->add(m_content);
    root->add(divider);
    setRoot(root);

    // The sizes need the design unit. ui() of a control with no scene yet may not be valid: if it isn't,
    // size() runs again when the control is completed.
    size();
    if (!m_sized)
        connect(this, SIGNAL(creationCompleted()), this, SLOT(size()));
}

void SongRow::size()
{
    UIConfig *config = ui();
    if (m_sized || !config)
        return;
    m_sized = true;
    m_content->setMinHeight(config->du(kCover));
    m_cover->setPreferredSize(config->du(kCover), config->du(kCover));
    m_cover->setMinWidth(config->du(kCover));
    m_cover->setMinHeight(config->du(kCover));
    m_offlineIcon->setPreferredSize(config->du(3.5f), config->du(3.5f));
    m_offlineIcon->setLeftMargin(config->du(1));
    m_statusLabel->setLeftMargin(config->du(1));
    m_column->setRightPadding(config->du(2.2f));
    // Without a cover, as far in as the status is from the right.
    m_column->setLeftPadding(config->du(m_imageShown ? 1.1f : 2.2f));
}

void SongRow::setTitle(const QString &title)
{
    if (title == m_title)
        return;
    m_title = title;
    m_titleLabel->setText(title);
    emit titleChanged();
}

void SongRow::setDescription(const QString &description)
{
    if (description == m_description)
        return;
    m_description = description;
    m_descriptionLabel->setText(description);
    m_descriptionLabel->setVisible(!description.isEmpty());
    emit descriptionChanged();
}

void SongRow::setStatus(const QString &status)
{
    if (status == m_status)
        return;
    m_status = status;
    m_statusLabel->setText(status);
    m_statusLabel->setVisible(!status.isEmpty());
    emit statusChanged();
}

// A bare path ("/accounts/...") is a local file; anything with a scheme ("asset:///", "file://") is a URL as is.
void SongRow::setImageSource(const QVariant &source)
{
    if (source == m_source)
        return;
    m_source = source;
    QUrl url;
    if (source.type() == QVariant::Url) {
        url = source.toUrl();
    } else {
        const QString text = source.toString();
        url = text.startsWith('/') ? QUrl::fromLocalFile(text) : QUrl(text);
    }
    if (url.isEmpty())
        m_cover->resetImageSource();
    else
        m_cover->setImageSource(url);
    emit imageSourceChanged();
}

void SongRow::setOffline(bool offline)
{
    if (offline == m_offline)
        return;
    m_offline = offline;
    m_offlineIcon->setVisible(offline);
    emit offlineChanged();
}

void SongRow::setTextFormat(int format)
{
    if (format == m_format)
        return;
    m_format = format;
    const TextFormat::Type type = static_cast<TextFormat::Type>(format);
    m_titleLabel->setTextFormat(type);
    m_statusLabel->setTextFormat(type);
    m_descriptionLabel->setTextFormat(type);
    emit textFormatChanged();
}

void SongRow::setImageShown(bool shown)
{
    if (shown == m_imageShown)
        return;
    m_imageShown = shown;
    m_cover->setVisible(shown);
    if (m_sized)
        m_column->setLeftPadding(ui()->du(shown ? 1.1f : 2.2f));
    emit imageShownChanged();
}

// Grey, as a pressed StandardListItem is on the dark theme (the album rows beside these; the user saw the
// primary red here in .140): Tengram's pressed-row grey, a step off the palette's plain #323232.
void SongRow::paintBackground()
{
    if (m_pressed)
        m_content->setBackground(Color::fromARGB(0xff464646u));
    else
        m_content->resetBackground();
}

void SongRow::select(bool)
{
}

void SongRow::activate(bool activated)
{
    m_pressed = activated;
    paintBackground();
}

void SongRow::reset(bool, bool activated)
{
    m_pressed = activated;
    paintBackground();
}
