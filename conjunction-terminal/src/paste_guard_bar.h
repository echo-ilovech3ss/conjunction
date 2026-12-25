#pragma once

#include <QPointer>
#include <QWidget>

#include "terminal_session.h"

class QCheckBox;
class QLabel;
class QPushButton;

namespace Conjunction {

// Inline question shown before a paste that would run commands on its own.
class PasteGuardBar : public QWidget {
    Q_OBJECT
public:
    explicit PasteGuardBar(QWidget *parent = nullptr);

    void ask(TerminalSession *session, const PasteRequest &request);
    TerminalSession *session() const { return m_session; }

public slots:
    void cancel();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void accept();
    void updatePreview();

    QPointer<TerminalSession> m_session;
    PasteRequest m_request;
    QString m_preview;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_previewLabel = nullptr;
    QCheckBox *m_trustCheck = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QPushButton *m_pasteButton = nullptr;
};

} // namespace Conjunction
