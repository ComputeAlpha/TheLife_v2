#pragma once

#include <string>
#include <string_view>

// The agent writes Markdown (the web UI renders it with react-markdown + GFM). Channels that cannot render Markdown
// get it translated here, so "**done**" never reaches a user with its asterisks:
//   toTelegramHtml  Telegram Bot API parse_mode=HTML: <b> <i> <s> <code> <pre> <a> <blockquote>; everything else
//                   escaped (& < >). Respects Telegram's nesting rules (no code inside bold or links; one level of
//                   blockquote). Headings become bold lines, list markers "•", tables plain rows.
//   toPlainText     the same text with the markers removed (desktop notifications, previews); links as "text (url)".
// Anything that does not parse as a marker pair stays literal (a lone "*", snake_case, 2*3). Never throws.
namespace thelife::markdown {

std::string toTelegramHtml(std::string_view md);
std::string toPlainText(std::string_view md);

}  // namespace thelife::markdown
