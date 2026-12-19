#pragma once

#include "ElaDialogHost.hpp"
#include <ElaLineEdit.h>
#include <ElaScrollBar.h>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QString>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVector>

#include <algorithm>
#include <functional>
#include <utility>

namespace productivity {

struct SearchEntry {
    QString cardId, itemId, name, cardLabel;
    QIcon icon;
};

class SearchDialog final : public aero_ela::Dialog {
public:
    SearchDialog(std::function<bool(QString, QString*)> openItem,
                 std::function<bool(QString, QString*)> locateItem,
                 QWidget* parent = nullptr)
        : aero_ela::Dialog(parent), openItem_(std::move(openItem)), locateItem_(std::move(locateItem)) {
        setWindowTitle(QStringLiteral("搜索卡片项目"));
        setObjectName(QStringLiteral("searchDialog"));

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, getAppBarHeight() + 14, 24, 20);
        layout->setSpacing(14);
        auto* title = new QHBoxLayout;
        auto* heading = aero_ela::label(QStringLiteral("搜索"), 26, this, true);
        heading->setObjectName(QStringLiteral("searchHeading"));
        heading->setWordWrap(false);
        aero_ela::role(heading, "heading");
        title->addWidget(heading);
        title->addStretch();
        count_ = aero_ela::label({}, 13, this);
        count_->setObjectName(QStringLiteral("searchCount"));
        aero_ela::role(count_, "caption");
        title->addWidget(count_);
        layout->addLayout(title);

        query_ = new ElaLineEdit(this);
        query_->setObjectName(QStringLiteral("searchQuery"));
        // Ela's input padding selector is keyed to the original object name.
        query_->setStyleSheet(QStringLiteral("#searchQuery{background:transparent;padding-left:10px;}"));
        query_->setMinimumHeight(36);
        query_->setAccessibleName(QStringLiteral("软件或文件名称"));
        query_->setPlaceholderText(QStringLiteral("输入软件或文件名称"));
        query_->setIsClearButtonEnable(true);
        heading->setBuddy(query_);
        layout->addWidget(query_);

        // Keep the two-column item API, including UI Automation selection by row.
        results_ = new QTreeWidget(this);
        results_->setObjectName(QStringLiteral("searchResults"));
        results_->setAccessibleName(QStringLiteral("搜索结果"));
        results_->setColumnCount(2);
        results_->setHeaderLabels({QStringLiteral("名称"), QStringLiteral("所属卡片")});
        results_->setRootIsDecorated(false);
        results_->setUniformRowHeights(true);
        results_->setIconSize(QSize(24, 24));
        results_->setMouseTracking(true);
        results_->setTextElideMode(Qt::ElideMiddle);
        results_->setSelectionMode(QAbstractItemView::SingleSelection);
        results_->setSelectionBehavior(QAbstractItemView::SelectRows);
        results_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        results_->setVerticalScrollBar(new ElaScrollBar(Qt::Vertical, results_));
        results_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        results_->setStyleSheet(QStringLiteral(
            "QTreeWidget#searchResults {background:white;color:#202124;border:1px solid #E0E3E8;"
            "border-radius:8px;selection-background-color:#E1F0FC;selection-color:#123957;}"
            "QTreeWidget#searchResults:focus {border-color:#0078D4;}"
            "QTreeWidget::item {padding:0 10px;border:0;}"
            "QTreeWidget::item:hover {background:#F1F5F9;}"
            "QTreeWidget::item:selected {background:#E1F0FC;color:#123957;}"
            "QHeaderView::section {padding:8px 10px;background:#F6F7F9;color:#536271;"
            "border:0;border-bottom:1px solid #E0E3E8;font-size:13px;}"));
        auto* header = results_->header();
        header->setStretchLastSection(false);
        header->setMinimumSectionSize(96);
        header->setSectionResizeMode(0, QHeaderView::Stretch);
        header->setSectionResizeMode(1, QHeaderView::Interactive);
        header->resizeSection(1, 190);
        aero_ela::role(header, "caption");
        layout->addWidget(results_, 1);

        // An empty state lives inside the viewport, so typing never shifts the footer.
        auto* emptyLayout = new QVBoxLayout(results_->viewport());
        status_ = aero_ela::label({}, 13, results_->viewport());
        status_->setObjectName(QStringLiteral("searchStatus"));
        status_->setAlignment(Qt::AlignCenter);
        status_->setAttribute(Qt::WA_TransparentForMouseEvents);
        aero_ela::role(status_, "caption");
        emptyLayout->addWidget(status_);

        error_ = new aero_ela::WrappingLabel(this);
        error_->setObjectName(QStringLiteral("searchError"));
        aero_ela::role(error_, "error");
        error_->setTextFormat(Qt::PlainText);
        error_->setWordWrap(true);
        error_->hide();
        layout->addWidget(error_);

        auto* buttons = new QHBoxLayout;
        buttons->setSpacing(10);
        auto* hint = aero_ela::label(QStringLiteral("↓ 选择　Enter 打开"), 12, this);
        aero_ela::role(hint, "caption");
        hint->setVisible(bool(openItem_));
        buttons->addWidget(hint);
        buttons->addStretch(1);
        open_ = aero_ela::button(QStringLiteral("打开"), this, true);
        open_->setObjectName(QStringLiteral("searchOpen"));
        open_->setDefault(true);
        buttons->addWidget(open_);
        locate_ = aero_ela::button(QStringLiteral("定位"), this);
        locate_->setObjectName(QStringLiteral("searchLocate"));
        locate_->setAutoDefault(true);
        buttons->addWidget(locate_);
        auto* close = aero_ela::button(QStringLiteral("关闭"), this);
        close->setObjectName(QStringLiteral("searchClose"));
        close->setAutoDefault(true);
        buttons->addWidget(close);
        layout->addLayout(buttons);

        connect(query_, &QLineEdit::textChanged, this, [this] {
            clearError();
            rebuildResults();
        });
        connect(results_, &QTreeWidget::itemSelectionChanged, this, [this] {
            clearError();
            updateActions();
        });
        connect(open_, &QPushButton::clicked, this, [this] { performAction(false); });
        connect(locate_, &QPushButton::clicked, this, [this] { performAction(true); });
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(results_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* row, int) {
            if (row == selectedRow())
                performAction(false);
        });
        new QShortcut(QKeySequence::Find, this, [this] {
            query_->setFocus(Qt::ShortcutFocusReason);
            query_->selectAll();
        });
        query_->installEventFilter(this);
        results_->installEventFilter(this);
        query_->setFocus();
        rebuildResults();
        aero_ela::setup(this, QSize(680, 520));
        setMinimumWidth(std::min(540, width()));
    }

    void setEntries(QVector<SearchEntry> entries) {
        entries_ = std::move(entries);
        rebuildResults();
    }

protected:
    void showEvent(QShowEvent* event) override {
        aero_ela::Dialog::showEvent(event);
        if (!event->spontaneous()) {
            query_->setFocus(Qt::OtherFocusReason);
            query_->selectAll();
        }
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (watched == query_ && key->key() == Qt::Key_Down
                && key->modifiers() == Qt::NoModifier && results_->topLevelItemCount()) {
                auto* row = selectedRow();
                results_->setCurrentItem(row ? row : results_->topLevelItem(0), 0,
                    QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                results_->setFocus(Qt::OtherFocusReason);
                return true;
            }
            if (watched == results_ && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
                && (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier)) {
                if (!key->isAutoRepeat())
                    performAction(false);
                return true;
            }
        }
        return aero_ela::Dialog::eventFilter(watched, event);
    }

private:
    QTreeWidgetItem* selectedRow() const {
        // Accessibility may select a row without making it the current index.
        const auto rows = results_->selectedItems();
        return rows.size() == 1 ? rows.constFirst() : nullptr;
    }

    void rebuildResults() {
        const auto* selection = selectedRow();
        const QString selectedId = selection ? selection->data(0, Qt::UserRole).toString() : QString();
        const QString query = query_->text();
        auto captionFont = results_->font();
        captionFont.setPixelSize(13);
        const QColor captionColor(QStringLiteral("#536271"));
        const QSize rowSize(0, std::max(38, results_->fontMetrics().height() + 12));

        // Populate detached items first: one model insertion, no per-role view updates.
        QList<QTreeWidgetItem*> rows;
        rows.reserve(entries_.size());
        QTreeWidgetItem* restore = nullptr;
        for (const auto& entry : std::as_const(entries_)) {
            if (!entry.name.contains(query, Qt::CaseInsensitive))
                continue;
            auto* row = new QTreeWidgetItem(QStringList{entry.name, entry.cardLabel});
            rows.append(row);
            row->setIcon(0, entry.icon);
            row->setSizeHint(0, rowSize);
            row->setSizeHint(1, rowSize);
            row->setToolTip(0, entry.name);
            row->setToolTip(1, entry.cardLabel);
            row->setForeground(1, captionColor);
            row->setFont(1, captionFont);
            row->setData(0, Qt::UserRole, entry.itemId);
            row->setData(0, Qt::UserRole + 1, entry.cardId);
            if (selection && selectedId == entry.itemId)
                restore = row;
        }
        {
            const QSignalBlocker block(results_);
            results_->clear();
            results_->addTopLevelItems(rows);
            if (restore) {
                results_->setCurrentItem(restore);
                results_->scrollToItem(restore);
            }
        }
        const int count = results_->topLevelItemCount();
        count_->setText((query.isEmpty() ? QStringLiteral("共 %1 项") : QStringLiteral("匹配 %1 项")).arg(count));
        status_->setText(query.isEmpty() ? QStringLiteral("卡片中暂无可搜索项目。")
                                         : QStringLiteral("未找到匹配的软件或文件。"));
        status_->setVisible(count == 0);
        updateActions();
    }

    void updateActions() {
        const bool hasSelection = selectedRow() != nullptr;
        open_->setEnabled(hasSelection && static_cast<bool>(openItem_));
        locate_->setEnabled(hasSelection && static_cast<bool>(locateItem_));
    }

    void clearError() {
        error_->clear();
        error_->hide();
    }

    void performAction(bool locate) {
        const auto* row = selectedRow();
        if (!row)
            return;
        const auto callback = locate ? locateItem_ : openItem_;
        if (!callback)
            return;
        const QString id = row->data(0, Qt::UserRole).toString();
        const QPointer<SearchDialog> alive(this);
        QString error;
        const bool succeeded = callback(id, &error);
        // The controller may refresh the rows or close and destroy this dialog.
        if (!alive)
            return;
        if (!succeeded) {
            error_->setText(error.isEmpty() ? (locate ? QStringLiteral("定位失败，请重试。")
                                                      : QStringLiteral("打开失败，请重试。"))
                                          : error);
            error_->show();
            return;
        }
        clearError();
        if (locate)
            hide();
    }

    QVector<SearchEntry> entries_;
    std::function<bool(QString, QString*)> openItem_, locateItem_;
    ElaLineEdit* query_ = nullptr;
    QTreeWidget* results_ = nullptr;
    QLabel* count_ = nullptr;
    QLabel* status_ = nullptr;
    QLabel* error_ = nullptr;
    QPushButton* open_ = nullptr;
    QPushButton* locate_ = nullptr;
};

} // namespace productivity
