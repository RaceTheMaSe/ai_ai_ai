#include "settings_dock.hpp"

#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>
#include <string>
#include <type_traits>
#include <units/quantity.hpp>
#include <variant>

namespace qt_app
{
namespace
{

using mp_units::one;
using mp_units::angular::radian;
using mp_units::si::metre;

QColor colorFromRgba(std::uint32_t rgba) noexcept
{
    return QColor(
        static_cast<int>((rgba >> 24) & 0xffu),
        static_cast<int>((rgba >> 16) & 0xffu),
        static_cast<int>((rgba >> 8) & 0xffu),
        static_cast<int>(rgba & 0xffu));
}

std::uint32_t rgbaFromColor(const QColor& c) noexcept
{
    return (static_cast<std::uint32_t>(c.red()) << 24) |
        (static_cast<std::uint32_t>(c.green()) << 16) |
        (static_cast<std::uint32_t>(c.blue()) << 8) |
        static_cast<std::uint32_t>(c.alpha());
}

} // namespace

SettingsDock::SettingsDock(config::SettingsRegistry& settings, QWidget* parent) : QDockWidget(QStringLiteral("Settings"), parent), settings_(settings)
{
    setObjectName(QStringLiteral("SettingsDock"));

    auto* root       = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(root);

    auto* scroll     = new QScrollArea(root);
    scroll->setWidgetResizable(true);
    auto* scrollBody = new QWidget(scroll);
    contentLayout_   = new QVBoxLayout(scrollBody);
    scroll->setWidget(scrollBody);
    rootLayout->addWidget(scroll);

    auto* btnRow      = new QHBoxLayout();
    auto* resetBtn    = new QPushButton(QStringLiteral("Reset Defaults"), root);
    auto* saveUserBtn = new QPushButton(QStringLiteral("Save user.ini"), root);
    btnRow->addWidget(resetBtn);
    btnRow->addWidget(saveUserBtn);
    rootLayout->addLayout(btnRow);

    setWidget(root);

    connect(resetBtn, &QPushButton::clicked, this, [this] {
        settings_.resetAll();
        rebuildForm();
        emit settingsChanged();
    });
    connect(saveUserBtn, &QPushButton::clicked, this, [this] {
        settings_.saveIni("user.ini", /*pinnedOnly=*/true);
    });

    rebuildForm();
}

void SettingsDock::rebuildForm()
{
    while (QLayoutItem* item = contentLayout_->takeAt(0))
    {
        if (QWidget* w = item->widget())
        {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }

    QWidget*     scrollBody = contentLayout_->parentWidget();
    auto*        container  = new QWidget(scrollBody);
    auto*        outer      = new QVBoxLayout(container);
    QFormLayout* activeForm = nullptr;
    std::string  activeCategory;

    for (config::SettingRef& ref : settings_.entries())
    {
        std::visit([&](auto* setting) {
            using ValueT = decltype(setting->val);

            if (setting->category != activeCategory)
            {
                activeCategory = std::string(setting->category);
                auto* heading  = new QLabel(
                    QStringLiteral("[%1]").arg(QString::fromStdString(activeCategory)),
                    container);
                outer->addWidget(heading);
                activeForm = new QFormLayout();
                outer->addLayout(activeForm);
            }

            const QString label = QString::fromUtf8(
                setting->name.data(), static_cast<qsizetype>(setting->name.size()));
            const QString tip = QString::fromUtf8(
                setting->description.data(),
                static_cast<qsizetype>(setting->description.size()));

            if constexpr (std::is_same_v<ValueT, bool>)
            {
                auto* box = new QCheckBox(container);
                box->setChecked(setting->val);
                box->setToolTip(tip);
                connect(box, &QCheckBox::toggled, this, [this, setting](bool checked) {
                    setting->set(checked);
                    emit settingsChanged();
                });
                activeForm->addRow(label, box);
            }
            else if constexpr (std::is_same_v<ValueT, int>)
            {
                auto* spin = new QSpinBox(container);
                spin->setRange(setting->min_val, setting->max_val);
                spin->setValue(setting->val);
                spin->setToolTip(tip);
                connect(spin, &QSpinBox::valueChanged, this, [this, setting](int v) {
                    setting->set(v);
                    emit settingsChanged();
                });
                activeForm->addRow(label, spin);
            }
            else if constexpr (std::is_same_v<ValueT, std::uint32_t>)
            {
                auto* btn = new QPushButton(
                    QStringLiteral("#%1").arg(setting->val, 8, 16, QLatin1Char('0')),
                    container);
                btn->setToolTip(tip);
                connect(btn, &QPushButton::clicked, this, [this, setting, btn] {
                    const QColor picked = QColorDialog::getColor(
                        colorFromRgba(setting->val),
                        this,
                        QStringLiteral("Pick RGBA Color"),
                        QColorDialog::ShowAlphaChannel);
                    if (!picked.isValid()) return;
                    setting->set(rgbaFromColor(picked));
                    btn->setText(
                        QStringLiteral("#%1").arg(setting->val, 8, 16, QLatin1Char('0')));
                    emit settingsChanged();
                });
                activeForm->addRow(label, btn);
            }
            else
            {
                auto* spin = new QDoubleSpinBox(container);
                spin->setDecimals(4);
                spin->setToolTip(tip);
                if constexpr (std::is_same_v<ValueT, units::Length>)
                {
                    spin->setSuffix(QStringLiteral(" m"));
                    spin->setRange(
                        (setting->min_val / (1.0 * metre)).numerical_value_in(one),
                        (setting->max_val / (1.0 * metre)).numerical_value_in(one));
                    spin->setValue((setting->val / (1.0 * metre)).numerical_value_in(one));
                    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, setting](double v) {
                        setting->set(v * metre);
                        emit settingsChanged();
                    });
                }
                else if constexpr (std::is_same_v<ValueT, units::Angle>)
                {
                    spin->setSuffix(QStringLiteral(" rad"));
                    spin->setRange(
                        (setting->min_val / radian).numerical_value_in(one),
                        (setting->max_val / radian).numerical_value_in(one));
                    spin->setValue((setting->val / radian).numerical_value_in(one));
                    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, setting](double v) {
                        setting->set(v * radian);
                        emit settingsChanged();
                    });
                }
                else if constexpr (std::is_same_v<ValueT, units::Curvature>)
                {
                    spin->setSuffix(QStringLiteral(" rad/m"));
                    spin->setRange(
                        (setting->min_val / (radian / metre)).numerical_value_in(one),
                        (setting->max_val / (radian / metre)).numerical_value_in(one));
                    spin->setValue((setting->val / (radian / metre)).numerical_value_in(one));
                    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, setting](double v) {
                        setting->set(v * (radian / metre));
                        emit settingsChanged();
                    });
                }
                else if constexpr (std::is_same_v<ValueT, units::CurvatureRate>)
                {
                    spin->setSuffix(QStringLiteral(" rad/m2"));
                    spin->setRange(
                        (setting->min_val / (radian / (metre * metre))).numerical_value_in(one),
                        (setting->max_val / (radian / (metre * metre))).numerical_value_in(one));
                    spin->setValue(
                        (setting->val / (radian / (metre * metre))).numerical_value_in(one));
                    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, setting](double v) {
                        setting->set(v * (radian / (metre * metre)));
                        emit settingsChanged();
                    });
                }
                else
                {
                    spin->setRange(setting->min_val, setting->max_val);
                    spin->setValue(setting->val);
                    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, setting](double v) {
                        setting->set(v);
                        emit settingsChanged();
                    });
                }
                activeForm->addRow(label, spin);
            }
        },
                   ref);
    }

    outer->addStretch(1);
    contentLayout_->addWidget(container);
}

} // namespace qt_app
