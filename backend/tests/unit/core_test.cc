#include <gtest/gtest.h>

#include <set>
#include <thread>

#include "auth/rate_limiter.h"
#include "core/crypto.h"
#include "core/ids.h"
#include "core/json.h"
#include "core/markdown.h"

using namespace thelife;

TEST(Ids, UuidV7FormatVersionAndVariant) {
  const auto id = ids::newUuidV7();
  ASSERT_TRUE(ids::isUuid(id)) << id;
  EXPECT_EQ(id[14], '7');                                   // version nibble
  EXPECT_NE(std::string("89ab").find(id[19]), std::string::npos);  // RFC 4122 variant
}

TEST(Ids, UuidV7IsTimeOrderedAcrossMilliseconds) {
  const auto a = ids::newUuidV7();
  std::this_thread::sleep_for(std::chrono::milliseconds(2));
  const auto b = ids::newUuidV7();
  EXPECT_LT(a, b);
}

TEST(Ids, UuidV7IsUnique) {
  std::set<std::string> seen;
  for (int i = 0; i < 10000; ++i) seen.insert(ids::newUuidV7());
  EXPECT_EQ(seen.size(), 10000u);
}

TEST(Ids, IsUuidRejectsMalformed) {
  EXPECT_FALSE(ids::isUuid(""));
  EXPECT_FALSE(ids::isUuid("not-a-uuid"));
  EXPECT_FALSE(ids::isUuid("0193a0b4-0000-7000-8000-00000000000g"));
  EXPECT_FALSE(ids::isUuid("0193a0b400007000800000000000000000"));
  EXPECT_TRUE(ids::isUuid("0193A0B4-0000-7000-8000-000000000001"));
}

TEST(Tokens, FormatPrefixAndHash) {
  const auto t = crypto::newToken(crypto::TokenKind::Device);
  EXPECT_EQ(t.token.size(), 47u);
  EXPECT_TRUE(t.token.starts_with("tld_"));
  EXPECT_EQ(t.prefix, t.token.substr(0, 8));
  EXPECT_EQ(t.hash.size(), 32u);
  EXPECT_EQ(crypto::hashPresentedToken(t.token), t.hash);
  EXPECT_NE(crypto::newToken(crypto::TokenKind::Device).token, t.token);
}

TEST(Tokens, MalformedTokensHashToEmpty) {
  const auto good = crypto::newToken(crypto::TokenKind::UserSession).token;
  EXPECT_TRUE(crypto::hashPresentedToken("").empty());
  EXPECT_TRUE(crypto::hashPresentedToken("tlx_" + good.substr(4)).empty());   // unknown kind
  EXPECT_TRUE(crypto::hashPresentedToken(good.substr(0, 46)).empty());       // too short
  EXPECT_TRUE(crypto::hashPresentedToken(good.substr(0, 46) + "=").empty()); // bad alphabet
  EXPECT_TRUE(crypto::hashPresentedToken(good + "A").empty());               // too long
}

TEST(Passwords, HashAndVerify) {
  const auto h = crypto::hashPassword("correct horse battery staple");
  EXPECT_TRUE(h.starts_with("$argon2id$"));
  EXPECT_TRUE(crypto::verifyPassword("correct horse battery staple", h));
  EXPECT_FALSE(crypto::verifyPassword("correct horse battery stapl", h));
  EXPECT_NE(crypto::hashPassword("correct horse battery staple"), h);  // salted
}

TEST(Passwords, RandomPasswordAlphabetAndLength) {
  const auto p = crypto::randomPassword();
  EXPECT_EQ(p.size(), 20u);
  EXPECT_EQ(p.find_first_of("0O1lI"), std::string::npos);
}

TEST(Json, RejectsDuplicateKeysAndTrailingGarbage) {
  EXPECT_NO_THROW(json::parse(R"({"a":1})"));
  EXPECT_THROW(json::parse(R"({"a":1,"a":2})"), std::invalid_argument);
  EXPECT_THROW(json::parse(R"({"a":1} x)"), std::invalid_argument);
  EXPECT_THROW(json::parse("{"), std::invalid_argument);
}

TEST(FailureLimiter, BlocksAfterMaxFailuresAndResets) {
  auth::FailureLimiter l(3, std::chrono::seconds(60));
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(l.blockedFor("k"), 0);
    l.recordFailure("k");
  }
  EXPECT_GT(l.blockedFor("k"), 0);
  EXPECT_EQ(l.blockedFor("other"), 0);
  l.reset("k");
  EXPECT_EQ(l.blockedFor("k"), 0);
}

TEST(FailureLimiter, WindowExpires) {
  auth::FailureLimiter l(1, std::chrono::seconds(1));
  l.recordFailure("k");
  EXPECT_GT(l.blockedFor("k"), 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  EXPECT_EQ(l.blockedFor("k"), 0);
}

TEST(Ids, UuidV7IsStrictlyIncreasingWithinOneMillisecond) {
  std::string prev = ids::newUuidV7();
  for (int i = 0; i < 5000; ++i) {
    const auto next = ids::newUuidV7();
    ASSERT_LT(prev, next) << "at " << i;
    ASSERT_EQ(next[14], '7');
    prev = next;
  }
}

// ------------------------------------------------------------------------------------- Markdown for channels

using thelife::markdown::toPlainText;
using thelife::markdown::toTelegramHtml;

TEST(Markdown, TelegramHtmlInlineSpans) {
  // The dogfood bug: "**xyz**" reached Telegram with its asterisks.
  EXPECT_EQ(toTelegramHtml("Logged: **Rust course**, 45 min"), "Logged: <b>Rust course</b>, 45 min");
  EXPECT_EQ(toTelegramHtml("__bold__ *it* _it_ ~~gone~~"), "<b>bold</b> <i>it</i> <i>it</i> <s>gone</s>");
  EXPECT_EQ(toTelegramHtml("run `a < b && c`"), "run <code>a &lt; b &amp;&amp; c</code>");
  EXPECT_EQ(toTelegramHtml("**bold *and italic***"), "<b>bold <i>and italic</i></b>");
  // Telegram forbids code inside bold or links: shown as text there.
  EXPECT_EQ(toTelegramHtml("**see `x`**"), "<b>see x</b>");
  EXPECT_EQ(toTelegramHtml("[Docs](https://ex.com/a?b=1&c=\"2\")"),
            "<a href=\"https://ex.com/a?b=1&amp;c=&quot;2&quot;\">Docs</a>");
  EXPECT_EQ(toTelegramHtml("[local](javascript:alert(1))"), "local");  // only web links become links
}

TEST(Markdown, LiteralsStayLiteral) {
  EXPECT_EQ(toTelegramHtml("2 * 3 * 4 and a lone ** here"), "2 * 3 * 4 and a lone ** here");
  EXPECT_EQ(toTelegramHtml("tasks_complete_occurrence and snake_case_name"), "tasks_complete_occurrence and snake_case_name");
  EXPECT_EQ(toTelegramHtml("1 < 2 > 0 & done"), "1 &lt; 2 &gt; 0 &amp; done");
  EXPECT_EQ(toTelegramHtml("\\*not italic\\*"), "*not italic*");
  EXPECT_EQ(toTelegramHtml("unclosed **bold"), "unclosed **bold");
  EXPECT_EQ(toTelegramHtml("Привет **мир** 👋"), "Привет <b>мир</b> 👋");
  EXPECT_EQ(toTelegramHtml(""), "");
}

TEST(Markdown, TelegramHtmlBlocks) {
  EXPECT_EQ(toTelegramHtml("## Today\n- **Gym** 1h\n  - legs\n* [x] read\n1. one"),
            "<b>Today</b>\n• <b>Gym</b> 1h\n  • legs\n☑ read\n1. one");
  EXPECT_EQ(toTelegramHtml("```cpp\nint a = b<c>;\n```\nafter"),
            "<pre><code class=\"language-cpp\">int a = b&lt;c&gt;;</code></pre>\nafter");
  EXPECT_EQ(toTelegramHtml("```\n**raw**\n```"), "<pre>**raw**</pre>");
  EXPECT_EQ(toTelegramHtml("> quoted **x**\n> more"), "<blockquote>quoted <b>x</b>\nmore</blockquote>");
  EXPECT_EQ(toTelegramHtml("| Task | Min |\n|---|---:|\n| Read | 30 |"), "<b>Task | Min</b>\nRead | 30");
  EXPECT_EQ(toTelegramHtml("a\n\n---\n\nb"), "a\n\n──────────\n\nb");
  // A span may wrap a line inside one paragraph, never across paragraphs.
  EXPECT_EQ(toTelegramHtml("**two\nlines**"), "<b>two\nlines</b>");
  EXPECT_EQ(toTelegramHtml("**one\n\ntwo**"), "**one\n\ntwo**");
}

TEST(Markdown, PlainTextDropsMarkers) {
  EXPECT_EQ(toPlainText("Logged: **Rust**, _45 min_ `x<y`"), "Logged: Rust, 45 min x<y");
  EXPECT_EQ(toPlainText("# Plan\n- see [docs](https://ex.com)"), "Plan\n• see docs (https://ex.com)");
  EXPECT_EQ(toPlainText("```\ncode\n```"), "code");
}
