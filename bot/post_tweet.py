"""Daily Markov-chain tweet bot.

Runs the C generator and posts one tweet to X. The tweet starts with the first
word of the most-liked reply to the bot's previous tweet, if that word can
start a tweet; otherwise it starts with a random word.

Meant to run from GitHub Actions (see .github/workflows/daily_tweet.yml), but
works locally too:
    python bot/post_tweet.py --dry-run --force

Secrets come from environment variables (GitHub repository secrets):
    X_API_KEY, X_API_SECRET, X_ACCESS_TOKEN, X_ACCESS_TOKEN_SECRET, X_BEARER_TOKEN
"""
import argparse
import datetime as dt
import json
import os
import re
import subprocess
import sys
from pathlib import Path
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parent.parent
STATE_FILE = Path(os.environ.get("BOT_STATE_FILE", ROOT / "state" / "bot_state.json"))

AUTHOR = os.environ.get("BOT_AUTHOR", "shakespeare")
MAX_CHARS = int(os.environ.get("BOT_MAX_CHARS", "280"))
TIMEZONE = ZoneInfo(os.environ.get("BOT_TIMEZONE", "Asia/Jerusalem"))
# GitHub cron runs in UTC and may delay or drop runs, so the workflow fires
# several times; the bot posts at the first run between POST_HOUR:00 and
# LATEST_HOUR:59 in TIMEZONE, at most once per day.
POST_HOUR = int(os.environ.get("BOT_POST_HOUR", "10"))
LATEST_HOUR = int(os.environ.get("BOT_LATEST_HOUR", "13"))
HISTORY_LENGTH = 30


def log(message):
    print(message, file=sys.stderr, flush=True)


# ---------- state ----------

def load_state():
    if STATE_FILE.exists():
        return json.loads(STATE_FILE.read_text(encoding="utf-8"))
    return {"last_tweet_id": None, "last_post_date": None, "history": []}


def save_state(state):
    STATE_FILE.parent.mkdir(parents=True, exist_ok=True)
    STATE_FILE.write_text(json.dumps(state, indent=2, ensure_ascii=False) + "\n",
                          encoding="utf-8")


# ---------- choosing the start word ----------

def first_word(text):
    """First real word of a reply: skips the leading @mentions and links."""
    for token in text.split():
        if token.startswith("@") or token.startswith("http"):
            continue
        return token.lstrip("#")
    return None


def seed_variants(word):
    """Spellings to try, best first. The generator's words are case sensitive
    and include punctuation, so 'Love!' should also try 'Love' and 'love'."""
    core = re.sub(r"^\W+|\W+$", "", word)  # strip punctuation around the word
    candidates = [word, core, core.lower(), core.capitalize()]
    unique = []
    for candidate in candidates:
        if candidate and candidate not in unique:
            unique.append(candidate)
    return unique


def most_liked_reply(replies, tweet_id, bot_user_id):
    """Most-liked direct reply to tweet_id, not written by the bot itself.
    Ties go to the earliest reply. Each reply is a dict with keys
    text, author_id, created_at (ISO string), like_count, replied_to."""
    direct = [r for r in replies
              if r["replied_to"] == str(tweet_id) and r["author_id"] != str(bot_user_id)]
    if not direct:
        return None
    return min(direct, key=lambda r: (-r["like_count"], r["created_at"]))


def fetch_replies(client, tweet_id):
    """Replies to tweet_id from the last 7 days (X's recent search window)."""
    response = client.search_recent_tweets(
        query=f"conversation_id:{tweet_id} is:reply",
        tweet_fields=["author_id", "created_at", "public_metrics", "referenced_tweets"],
        max_results=100,
    )
    replies = []
    for tweet in response.data or []:
        replied_to = next((ref.id for ref in (tweet.referenced_tweets or [])
                           if ref.type == "replied_to"), None)
        replies.append({
            "text": tweet.text,
            "author_id": str(tweet.author_id),
            "created_at": tweet.created_at.isoformat(),
            "like_count": tweet.public_metrics.get("like_count", 0),
            "replied_to": str(replied_to),
        })
    return replies


# ---------- generating and posting ----------

def generator_path():
    name = "tweets_generator.exe" if os.name == "nt" else "tweets_generator"
    return Path(os.environ.get("BOT_GENERATOR", ROOT / name))


def generate_tweet(seeds):
    command = [str(generator_path()), "--author", AUTHOR, "--chars", str(MAX_CHARS)]
    for seed in seeds:
        command += ["--seed", seed]
    result = subprocess.run(command, capture_output=True, cwd=ROOT)
    log(result.stderr.decode("utf-8", errors="replace").strip())
    if result.returncode != 0:
        raise RuntimeError(f"generator failed with exit code {result.returncode}")
    tweet = result.stdout.decode("utf-8").strip()
    if not tweet or len(tweet) > MAX_CHARS:
        raise RuntimeError(f"generator returned an unusable tweet: {tweet!r}")
    return tweet


SECRET_NAMES = ["X_API_KEY", "X_API_SECRET", "X_ACCESS_TOKEN",
                "X_ACCESS_TOKEN_SECRET", "X_BEARER_TOKEN"]


def secret(name):
    """A secret from the environment, without stray spaces or line breaks
    (a pasted newline at the end of a GitHub secret breaks the signature)."""
    return os.environ.get(name, "").strip()


def describe_secrets():
    """Logs the shape of each secret (never its value) to spot mix-ups."""
    for name in SECRET_NAMES:
        raw = os.environ.get(name, "")
        value = raw.strip()
        notes = [f"length {len(value)}"]
        if raw != value:
            notes.append("HAD SPACES/NEWLINES AROUND IT (removed)")
        if not value:
            notes.append("MISSING")
        if name == "X_ACCESS_TOKEN":
            notes.append("digits-dash shape: " + ("yes" if re.fullmatch(r"\d+-\w+", value) else "NO"))
        if name == "X_BEARER_TOKEN":
            notes.append("starts with AAAA: " + ("yes" if value.startswith("AAAA") else "NO"))
        if name in ("X_API_KEY", "X_API_SECRET") and not re.fullmatch(r"\w+", value):
            notes.append("CONTAINS UNEXPECTED CHARACTERS (Client ID/Secret instead?)")
        log(f"  {name}: {', '.join(notes)}")


def explain_x_error(client, error):
    """Logs everything X said about a failed request, and whether the same
    keys can at least log in, to tell bad keys from missing permissions."""
    response = getattr(error, "response", None)
    if response is not None:
        log(f"X answered {response.status_code}: {response.text[:500]}")
    log("Secrets as received:")
    describe_secrets()
    try:
        me = client.get_me(user_auth=True)
        log(f"Login test OK: the keys belong to @{me.data.username}. "
            "So the keys are valid; posting itself is refused "
            "(app permissions, access level or credit).")
    except Exception as login_error:
        login_response = getattr(login_error, "response", None)
        detail = login_response.text[:300] if login_response is not None else login_error
        log(f"Login test FAILED too ({detail}). X rejects these keys themselves.")


def make_client():
    import tweepy  # imported here so --dry-run works without it installed
    return tweepy.Client(
        bearer_token=secret("X_BEARER_TOKEN"),
        consumer_key=secret("X_API_KEY"),
        consumer_secret=secret("X_API_SECRET"),
        access_token=secret("X_ACCESS_TOKEN"),
        access_token_secret=secret("X_ACCESS_TOKEN_SECRET"),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--dry-run", action="store_true",
                        help="print the tweet instead of posting; state is not changed")
    parser.add_argument("--force", action="store_true",
                        help="ignore the posting hour and the once-a-day check")
    parser.add_argument("--fake-replies", type=Path,
                        help="JSON file with replies to use instead of asking X (testing)")
    args = parser.parse_args()

    state = load_state()
    now = dt.datetime.now(TIMEZONE)
    today = now.date().isoformat()
    if not args.force:
        if state.get("last_post_date") == today:
            log(f"Already posted today ({today}); nothing to do.")
            return 0
        if not POST_HOUR <= now.hour <= LATEST_HOUR:
            log(f"It is {now:%H:%M} in {TIMEZONE.key}; posting happens between "
                f"{POST_HOUR}:00 and {LATEST_HOUR}:59.")
            return 0

    client = None
    seeds = []
    reply = None
    last_id = state.get("last_tweet_id")
    if last_id:
        try:
            if args.fake_replies:
                replies = json.loads(args.fake_replies.read_text(encoding="utf-8"))
                bot_user_id = "0"
            else:
                client = make_client()
                replies = fetch_replies(client, last_id)
                # an access token looks like "<user id>-<random>"
                bot_user_id = secret("X_ACCESS_TOKEN").split("-", 1)[0]
            reply = most_liked_reply(replies, last_id, bot_user_id)
        except Exception as error:  # replies are a bonus; never skip the tweet for them
            log(f"Could not read replies ({error}); using a random start word.")
    if reply:
        word = first_word(reply["text"])
        log(f"Most-liked reply ({reply['like_count']} likes): {reply['text']!r}")
        if word:
            seeds = seed_variants(word)
            log(f"Seed candidates: {seeds}")
    else:
        log("No reply to use; starting with a random word.")

    tweet = generate_tweet(seeds)
    print(tweet)
    if args.dry_run:
        log("Dry run: not posted, state unchanged.")
        return 0

    client = client or make_client()
    try:
        response = client.create_tweet(text=tweet)
    except Exception as error:
        log(f"Posting failed: {error}")
        explain_x_error(client, error)
        return 1
    tweet_id = str(response.data["id"])
    log(f"Posted tweet {tweet_id}")
    state["last_tweet_id"] = tweet_id
    state["last_post_date"] = today
    state["history"] = ([{"date": today, "id": tweet_id, "text": tweet,
                          "seed": seeds[0] if seeds else None}]
                        + state.get("history", []))[:HISTORY_LENGTH]
    save_state(state)
    return 0


if __name__ == "__main__":
    sys.exit(main())
