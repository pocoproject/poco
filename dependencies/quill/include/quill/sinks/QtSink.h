/**
 * @page copyright
 * Copyright(c) 2020-present, Odysseas Georgoudis & quill contributors.
 * Distributed under the MIT License (http://opensource.org/licenses/MIT)
 */

#pragma once

#include "quill/core/Attributes.h"
#include "quill/core/Common.h"
#include "quill/core/LogLevel.h"
#include "quill/core/PatternFormatterOptions.h"
#include "quill/core/QuillError.h"
#include "quill/sinks/LogRecord.h"
#include "quill/sinks/Sink.h" // IWYU pragma: export

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include <QColor>
#include <QMetaObject>
#include <QObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScrollBar>
#include <QString>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextEdit>

QUILL_BEGIN_NAMESPACE

QUILL_BEGIN_EXPORT

/** A record as QtSink hands it to the application */
struct QtLogLine
{
  LogLevel log_level;
  QString text; /**< The record formatted with the pattern, without the newline at its end */
};

/**
 * The options of QtSink
 */
class QtSinkConfig
{
public:
  /** Sets default colours, readable on a light and on a dark background */
  QtSinkConfig()
  {
    QColor const grey{128, 128, 128};
    assign_colour_to_log_level(LogLevel::TraceL3, grey);
    assign_colour_to_log_level(LogLevel::TraceL2, grey);
    assign_colour_to_log_level(LogLevel::TraceL1, grey);
    assign_colour_to_log_level(LogLevel::Debug, grey);
    assign_colour_to_log_level(LogLevel::Backtrace, grey);
    assign_colour_to_log_level(LogLevel::Warning, QColor{200, 120, 0});
    assign_colour_to_log_level(LogLevel::Error, QColor{220, 40, 40});
    assign_colour_to_log_level(LogLevel::Critical, QColor{200, 40, 200});
  }

  /**
   * Sets the colour of the lines of a log level in a text widget
   * @param log_level the log level
   * @param colour the colour, or QColor{} for the text colour of the widget
   */
  QUILL_ATTRIBUTE_COLD void assign_colour_to_log_level(LogLevel log_level, QColor const& colour)
  {
    _log_level_colours[static_cast<size_t>(log_level)] = colour;
  }

  /**
   * @brief Sets a pattern for this sink, used instead of the pattern of the logger
   */
  QUILL_ATTRIBUTE_COLD void set_override_pattern_formatter_options(std::optional<PatternFormatterOptions> const& options)
  {
    _override_pattern_formatter_options = options;
  }

  /** Getters **/
  QUILL_NODISCARD QColor const& log_level_colour(LogLevel log_level) const noexcept
  {
    return _log_level_colours[static_cast<size_t>(log_level)];
  }

  QUILL_NODISCARD std::optional<PatternFormatterOptions> const& override_pattern_formatter_options() const noexcept
  {
    return _override_pattern_formatter_options;
  }

private:
  std::array<QColor, LogLevelCount> _log_level_colours;
  std::optional<PatternFormatterOptions> _override_pattern_formatter_options;
};

/**
 * @brief A sink that shows the log in a Qt application: in a QPlainTextEdit or a QTextEdit, each
 * log level in its colour, or in any other object.
 *
 * The backend collects the lines and hands them over in batches when it flushes the sink. The
 * thread of the widget inserts them when its event loop runs, so flush_log() does not wait for
 * them. The widget can be destroyed before the sink, which then discards the lines.
 *
 * Needs Qt 5.10 or later. The application links Qt Widgets.
 */
class QtSink : public Sink
{
public:
  /**
   * Shows the log in a text widget, and scrolls with it while the end of the text is in view. Limit
   * the number of lines with QPlainTextEdit::setMaximumBlockCount().
   */
  explicit QtSink(QPlainTextEdit* text_edit, QtSinkConfig const& config = QtSinkConfig{})
    : QtSink(text_edit, _make_append(text_edit, config), config)
  {
  }

  /** As for QPlainTextEdit. The limit of a QTextEdit is QTextDocument::setMaximumBlockCount() */
  explicit QtSink(QTextEdit* text_edit, QtSinkConfig const& config = QtSinkConfig{})
    : QtSink(text_edit, _make_append(text_edit, config), config)
  {
  }

  /**
   * Hands the log to any object, e.g. the model of a list view
   * @param object the object, whose thread runs an event loop. Move it to that thread before
   * @param show_lines called on that thread, as long as `object` exists
   * @param config the options. The colours apply to text widgets only
   * @throws QuillError if object is nullptr
   */
  QtSink(QObject* object, std::function<void(std::vector<QtLogLine> const&)> show_lines,
         QtSinkConfig const& config = QtSinkConfig{})
    : Sink(config.override_pattern_formatter_options()), _object(object), _show_lines(std::move(show_lines))
  {
    if (!object)
    {
      QUILL_THROW(QuillError{"QtSink requires a widget or an object"});
    }

    _receiver = new QObject{};
    _receiver->moveToThread(object->thread());
  }

  ~QtSink() override
  {
    _hand_over_lines();
    _receiver->deleteLater();
  }

  /**
   * @brief Adds the record to the lines that the next flush hands over
   */
  QUILL_ATTRIBUTE_HOT void write_log(LogRecord const& record) override
  {
    std::string_view line = record.log_statement;

    if (!line.empty() && (line.back() == '\n'))
    {
      line.remove_suffix(1);
    }

    _lines.push_back(
      QtLogLine{record.log_level, QString::fromUtf8(line.data(), static_cast<int>(line.size()))});

    // The backend does not flush the sinks while it is busy
    if (_lines.size() == max_batch_size)
    {
      _hand_over_lines();
    }
  }

  /**
   * @brief Hands the collected lines to the thread of the widget
   */
  QUILL_ATTRIBUTE_HOT void flush_sink(SinkFlushReason) override { _hand_over_lines(); }

private:
  void _hand_over_lines()
  {
    if (_lines.empty())
    {
      return;
    }

    // Posted to an object of the sink, as the one of the application can be destroyed meanwhile.
    // Only the thread of that object can tell whether it still exists
    QMetaObject::invokeMethod(
      _receiver,
      [object = _object, show_lines = _show_lines, lines = std::move(_lines)]()
      {
        if (object)
        {
          show_lines(lines);
        }
      },
      Qt::QueuedConnection);

    _lines.clear();
  }

  template <typename TTextEdit>
  QUILL_NODISCARD static std::function<void(std::vector<QtLogLine> const&)> _make_append(TTextEdit* text_edit,
                                                                                         QtSinkConfig const& config)
  {
    return [text_edit, config](std::vector<QtLogLine> const& lines)
    {
      // Qt can leave the end of the text a few pixels below the view, e.g. when it shows the widget
      QScrollBar* const scroll_bar = text_edit->verticalScrollBar();
      bool const is_at_end = scroll_bar->maximum() - scroll_bar->value() < scroll_bar->singleStep();

      // A cursor of its own keeps the selection of the user
      QTextCursor cursor{text_edit->document()};
      cursor.movePosition(QTextCursor::End);
      cursor.beginEditBlock();

      for (QtLogLine const& line : lines)
      {
        QTextCharFormat format;
        QColor const& colour = config.log_level_colour(line.log_level);

        if (colour.isValid())
        {
          format.setForeground(colour);
        }

        if (!cursor.atStart())
        {
          cursor.insertBlock();
        }

        cursor.insertText(line.text, format);
      }

      cursor.endEditBlock();

      if (is_at_end)
      {
        scroll_bar->setValue(scroll_bar->maximum());
      }
    };
  }

private:
  static constexpr size_t max_batch_size{1000};

  std::vector<QtLogLine> _lines;
  QPointer<QObject> _object;
  std::function<void(std::vector<QtLogLine> const&)> _show_lines;
  QObject* _receiver{nullptr};
};

QUILL_END_EXPORT

QUILL_END_NAMESPACE
