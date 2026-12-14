#pragma once

#include <QEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>

// Gives the keyboard back to the window when a press lands outside the text
// field that has it. The single-key shortcuts stand aside while a field has
// the keyboard, and a click on the graph or a slider takes no focus itself,
// so without this a field clicked once would keep every key until Enter or
// Escape.
class FocusGuard : public QObject {
public:
    explicit FocusGuard(QQuickWindow *window) : QObject(window), m_window(window) {
        window->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched != m_window || event->type() != QEvent::MouseButtonPress)
            return false;
        QQuickItem *field = m_window->activeFocusItem();
        if (!field || field->property("cursorPosition").isNull())
            return false;
        const QPointF at = static_cast<QMouseEvent *>(event)->scenePosition();
        // Focusing the root item would hand the focus straight back to the
        // field (it is the root's focused child), so the field lets go.
        if (!field->contains(field->mapFromScene(at)))
            field->setFocus(false, Qt::MouseFocusReason);
        return false;  // the press still goes where it was going
    }

private:
    QQuickWindow *m_window;
};
