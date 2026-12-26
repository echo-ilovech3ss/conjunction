#include "paste_guard_bar.h"
#include "paste_safety.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>

namespace Conjunction {

namespace {

QString titleFor(const PasteCheck &check)
{
    const QString sudo = check.usesSudo ? QStringLiteral(", including sudo") : QString();
    switch (check.commandLines) {
    case 0:
        return QStringLiteral("Paste a line break? It works like pressing Enter.");
    case 1:
        return QStringLiteral("Paste 1 line%1? It may run right away.").arg(sudo);
    default:
        return QStringLiteral("Paste %1 lines%2? They may run right away.").arg(check.commandLines).arg(sudo);
    }
}

} // namespace

PasteGuardBar::PasteGuardBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("PasteGuardBar"));
    setAttribute(Qt::WA_StyledBackground);

    // Plain text: clipboard contents must never be interpreted as rich text.
    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("PasteGuardTitle"));
    m_titleLabel->setTextFormat(Qt::PlainText);
    m_titleLabel->setWordWrap(true);

    m_previewLabel = new QLabel(this);
    m_previewLabel->setObjectName(QStringLiteral("PasteGuardPreview"));
    m_previewLabel->setTextFormat(Qt::PlainText);
    m_previewLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_previewLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    m_trustCheck = new QCheckBox(QStringLiteral("&Don't ask again this session"), this);
    m_trustCheck->setToolTip(QStringLiteral("Applies to this pane until it is closed"));
    m_cancelButton = new QPushButton(QStringLiteral("&Cancel"), this);
    m_pasteButton = new QPushButton(QStringLiteral("&Paste"), this);

    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(6);
    layout->addWidget(m_titleLabel, 0, 0);
    layout->addWidget(m_cancelButton, 0, 1);
    layout->addWidget(m_pasteButton, 0, 2);
    layout->addWidget(m_previewLabel, 1, 0);
    layout->addWidget(m_trustCheck, 1, 1, 1, 2);
    layout->setColumnStretch(0, 1);

    connect(m_cancelButton, &QPushButton::clicked, this, &PasteGuardBar::cancel);
    connect(m_pasteButton, &QPushButton::clicked, this, &PasteGuardBar::accept);
    hide();
}

void PasteGuardBar::ask(TerminalSession *session, const PasteRequest &request)
{
    const PasteCheck check = checkPaste(request.text);
    m_session = session;
    m_request = request;
    m_preview = check.firstLine;

    m_titleLabel->setText(titleFor(check));
    m_trustCheck->setChecked(false);
    show();
    updatePreview();
    // Cancel has the focus, so an Enter typed out of habit after pasting runs nothing.
    m_cancelButton->setFocus();
}

void PasteGuardBar::cancel()
{
    const bool hadFocus = isAncestorOf(QApplication::focusWidget());
    hide();
    m_request = PasteRequest();
    if (hadFocus && m_session) {
        m_session->focusTerminal();
    }
    m_session = nullptr;
}

void PasteGuardBar::accept()
{
    const QPointer<TerminalSession> session = m_session;
    const PasteRequest request = m_request;
    const bool trust = m_trustCheck->isChecked();
    cancel();
    if (session && session->confirmPaste(request) && trust) {
        session->trustPastes();
    }
}

void PasteGuardBar::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        cancel();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (auto *button = qobject_cast<QAbstractButton *>(focusWidget())) {
            button->click();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

void PasteGuardBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updatePreview();
}

void PasteGuardBar::updatePreview()
{
    m_previewLabel->setText(
        m_previewLabel->fontMetrics().elidedText(m_preview, Qt::ElideRight, m_previewLabel->width()));
}

} // namespace Conjunction
