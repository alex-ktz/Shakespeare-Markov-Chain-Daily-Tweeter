# Markov Chain Tweet Generator

A Markov chain (written in C) trained on the works of 13 authors in English,
French and Hebrew, generating tweets in their style. A GitHub Actions bot posts
one Shakespeare tweet to X every morning between 07:00 and 10:00 (Israel time).

## Running it locally

```sh
gcc -O2 -std=c99 -DDATA_DIR="\"$PWD\"" tweets_generator.c markov_chain.c linked_list.c -o tweets_generator
./tweets_generator                       # interactive questions
./tweets_generator --list-authors        # author keys
./tweets_generator --author shakespeare --chars 280 --seed love
```

In CLion, the CMake project sets `DATA_DIR` automatically.

## The daily bot

Each run of [.github/workflows/daily_tweet.yml](.github/workflows/daily_tweet.yml):

1. builds the generator on a fresh Linux machine;
2. reads the replies to yesterday's tweet and takes the first word of the
   **most-liked** reply (if it can start a tweet; otherwise a random word);
3. generates a tweet of at most 280 characters and posts it;
4. saves the new tweet's id in [state/bot_state.json](state/bot_state.json)
   (committed back to the repo) so tomorrow's run can find its replies.

GitHub's cron runs in UTC and may delay or drop runs, so the workflow starts
several times each morning and the bot posts at the first run between 07:00 and
09:59 in Israel, at most once a day, in both summer and winter time.

### One-time setup

1. **Bot account on X**: in its settings, turn on the *Automated* label and
   link your own account as the managing account.
2. **Developer account** at <https://developer.x.com>, with some pay-per-use
   credit (one post and one reply search a day cost a few cents a month).
3. **Create an app**, set its permissions to **Read and write**, *then*
   generate the keys (keys made before that change stay read-only).
4. In this GitHub repo, go to **Settings → Secrets and variables → Actions**
   and add five repository secrets:
   `X_API_KEY`, `X_API_SECRET`, `X_ACCESS_TOKEN`, `X_ACCESS_TOKEN_SECRET`,
   `X_BEARER_TOKEN`.
5. **Test**: on the **Actions** tab choose *Daily tweet → Run workflow*.
   With *Dry run* ticked it only prints the tweet in the log. Untick it to
   post for real (a manual post counts as that day's tweet).

To change the author, length, time or time zone, edit the `BOT_*` values in
the workflow file.

### Testing the bot locally

```sh
pip install -r bot/requirements.txt
python bot/post_tweet.py --dry-run --force
```

## Project layout

| Path | What |
|---|---|
| `markov_chain.c/.h`, `linked_list.c/.h` | the Markov chain (hash table for words, per-word hash index for followers) |
| `tweets_generator.c` | interactive questions and the command-line mode |
| `data/` | cleaned training texts, one file per author |
| `tools/` | scripts that cleaned the texts (Project Gutenberg, Project Ben-Yehuda) |
| `shakespear/` | the original Folger Shakespeare text files |
| `bot/` | the X posting script |

## Text sources

- **Shakespeare**: [Folger Shakespeare](https://www.folger.edu/explore/shakespeares-works/),
  Folger Shakespeare Library, licensed
  [CC BY-NC 3.0](https://creativecommons.org/licenses/by-nc/3.0/).
  The texts in `data/shakespeare_clean.txt` are a modified (cleaned) version.
- **Wilde, Dickens, Hugo, Dumas, Verne, Zola, Maupassant, Molière**:
  [Project Gutenberg](https://www.gutenberg.org) (public domain).
- **Bialik, Brenner, Ahad Ha'am, Smolenskin**:
  [Project Ben-Yehuda](https://benyehuda.org) (public domain).
