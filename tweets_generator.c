#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include <time.h>
#include "markov_chain.h"
#ifdef _WIN32
#include <windows.h> // SetConsoleOutputCP / SetConsoleCP for UTF-8 text
#endif

#define FILE_PATH_ERROR "Error: incorrect file path"
#define DELIMITERS " \n\t\r"
#define MAX_LINE_LEN 1000
#define MAX_PATH_LEN 1024
#define MIN_WORDS_PER_TWEET 2
#define MAX_WORDS_PER_TWEET 1000
#define MAX_TWEETS 1000
#define MIN_CHARS_PER_TWEET 10
#define MAX_CHARS_PER_TWEET 10000
#define MAX_START_ATTEMPTS 100000
#define LIMIT_BY_WORDS 1
#define LIMIT_BY_CHARS 2
#define BASE_TEN 10

// Folder holding the training texts; set by CMake so the program finds them
// no matter which directory it is run from.
#ifndef DATA_DIR
#define DATA_DIR "."
#endif

#define DEFAULT_CLI_CHARS 280 // like a real X post
#define MAX_CLI_SEEDS 32

typedef struct Author {
    const char *key;       // short name for the command line: --author shakespeare
    const char *name;
    const char *file_name;
} Author;

static const Author AUTHORS[] = {
    {"shakespeare", "William Shakespeare (EN)", "data/shakespeare_clean.txt"},
    {"wilde", "Oscar Wilde (EN)", "data/wilde_clean.txt"},
    {"dickens", "Charles Dickens (EN)", "data/dickens_clean.txt"},
    {"hugo", "Victor Hugo (FR)", "data/hugo_clean.txt"},
    {"dumas", "Alexandre Dumas (FR)", "data/dumas_clean.txt"},
    {"verne", "Jules Verne (FR)", "data/verne_clean.txt"},
    {"zola", "Emile Zola (FR)", "data/zola_clean.txt"},
    {"maupassant", "Guy de Maupassant (FR)", "data/maupassant_clean.txt"},
    {"moliere", "Moliere (FR)", "data/moliere_clean.txt"},
    {"bialik", "Hayim Nahman Bialik (HE)", "data/bialik_clean.txt"},
    {"brenner", "Yosef Haim Brenner (HE)", "data/brenner_clean.txt"},
    {"ahadhaam", "Ahad Ha'am (HE)", "data/ahadhaam_clean.txt"},
    {"smolenskin", "Peretz Smolenskin (HE)", "data/smolenskin_clean.txt"},
};
#define NUM_AUTHORS ((int) (sizeof(AUTHORS) / sizeof(AUTHORS[0])))

/* ---------- reading answers from the user ---------- */

/**
 * Prints the prompt and reads one line into buf, without the trailing
 * newline and surrounding whitespace.
 * @return EXIT_SUCCESS, or EXIT_FAILURE on end of input.
 */
static int read_answer(const char *prompt, char *buf, size_t buf_size)
{
    printf("%s", prompt);
    fflush(stdout);
    if (fgets(buf, (int) buf_size, stdin) == NULL)
    {
        return EXIT_FAILURE;
    }
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] != '\n' && !feof(stdin))
    {
        // line was too long: throw away the rest of it
        int c;
        while ((c = getchar()) != '\n' && c != EOF)
        {
        }
    }
    while (len > 0 && isspace((unsigned char) buf[len - 1]))
    {
        buf[--len] = '\0';
    }
    size_t start = 0;
    while (isspace((unsigned char) buf[start]))
    {
        start++;
    }
    memmove(buf, buf + start, len - start + 1);
    return EXIT_SUCCESS;
}

/**
 * Asks until the user enters a whole number in [min, max].
 * @return EXIT_SUCCESS, or EXIT_FAILURE on end of input.
 */
static int ask_int(const char *prompt, int min, int max, int *result)
{
    char buf[MAX_LINE_LEN];
    while (read_answer(prompt, buf, sizeof(buf)) == EXIT_SUCCESS)
    {
        char *end = NULL;
        long value = strtol(buf, &end, BASE_TEN);
        if (buf[0] != '\0' && *end == '\0' && value >= min && value <= max)
        {
            *result = (int) value;
            return EXIT_SUCCESS;
        }
        printf("Please enter a whole number between %d and %d.\n", min, max);
    }
    return EXIT_FAILURE;
}

/**
 * Asks until the user answers yes or no.
 * @return EXIT_SUCCESS, or EXIT_FAILURE on end of input.
 */
static int ask_yes_no(const char *prompt, bool *result)
{
    char buf[MAX_LINE_LEN];
    while (read_answer(prompt, buf, sizeof(buf)) == EXIT_SUCCESS)
    {
        for (char *p = buf; *p != '\0'; p++)
        {
            *p = (char) tolower((unsigned char) *p);
        }
        if (strcmp(buf, "y") == 0 || strcmp(buf, "yes") == 0)
        {
            *result = true;
            return EXIT_SUCCESS;
        }
        if (strcmp(buf, "n") == 0 || strcmp(buf, "no") == 0)
        {
            *result = false;
            return EXIT_SUCCESS;
        }
        printf("Please answer y or n.\n");
    }
    return EXIT_FAILURE;
}

/**
 * Checks whether word can start a tweet: a single word that is in the chain,
 * can be continued (has at least one word that follows it), and fits the
 * character limit.
 * @return NULL and sets *result if usable, otherwise the reason it isn't.
 */
static const char *check_start_word(MarkovChain *chain, const char *word,
                                    int max_chars, MarkovNode **result)
{
    if (word[0] == '\0' || strpbrk(word, DELIMITERS) != NULL)
    {
        return "it is not exactly one word";
    }
    Node *node = get_node_from_database(chain, (char *) word);
    if (node == NULL)
    {
        return "it is not in the database (words are case sensitive and "
               "include punctuation)";
    }
    if (node->data->length == 0)
    {
        return "it only appears at the end of sentences, so a tweet can't "
               "continue from it";
    }
    if (max_chars > 0 && utf8_length(word) > (size_t) max_chars)
    {
        return "it is longer than the character limit";
    }
    *result = node->data;
    return NULL;
}

/**
 * Asks until the user enters a word that check_start_word accepts.
 * @return EXIT_SUCCESS, or EXIT_FAILURE on end of input.
 */
static int ask_start_word(const char *prompt, MarkovChain *chain,
                          int max_chars, MarkovNode **result)
{
    char buf[MAX_LINE_LEN];
    while (read_answer(prompt, buf, sizeof(buf)) == EXIT_SUCCESS)
    {
        const char *problem = check_start_word(chain, buf, max_chars, result);
        if (problem == NULL)
        {
            return EXIT_SUCCESS;
        }
        printf("Can't start with \"%s\": %s. Try another.\n", buf, problem);
    }
    return EXIT_FAILURE;
}

/* ---------- training ---------- */

int fill_database(FILE *fp, int const words_to_read, MarkovChain *markov_chain)
{
    char line[MAX_LINE_LEN];
    int count = 0;
    Node *first = NULL; // kept across lines so sentences can span lines
    while (fgets(line, MAX_LINE_LEN, fp) != NULL)
    {
        char *word = strtok(line, DELIMITERS);
        while (word != NULL)
        {
            if (count >= words_to_read)
            {
                return EXIT_SUCCESS;
            }
            Node *sec = add_to_database(markov_chain, word);
            if (sec == NULL)
            {
                return EXIT_FAILURE;
            }
            count++;
            if (first != NULL && !end_with_dot(first->data->data))
            {
                if (add_node_to_frequency_list(first->data, sec->data) == EXIT_FAILURE)
                {
                    return EXIT_FAILURE;
                }
            }
            first = sec;
            word = strtok(NULL, DELIMITERS);
        }
    }
    return EXIT_SUCCESS;
}

/**
 * Creates a chain and trains it on the given file.
 * @return the chain, or NULL on failure (an error is printed).
 */
static MarkovChain *train_chain(const char *path)
{
    FILE *file = fopen(path, "r");
    if (file == NULL)
    {
        fprintf(stderr, FILE_PATH_ERROR " (%s)\n", path);
        return NULL;
    }
    MarkovChain *chain = calloc(1, sizeof(MarkovChain)); // zeroes the hash table fields
    if (chain)
    {
        chain->database = calloc(1, sizeof(LinkedList));
    }
    if (!chain || !chain->database || fill_database(file, INT_MAX, chain) == EXIT_FAILURE)
    {
        free_database(&chain);
        fclose(file);
        fprintf(stderr, ALLOCATION_ERROR_MESSAGE);
        return NULL;
    }
    fclose(file);
    return chain;
}

/* ---------- main ---------- */

static int choose_author(const Author **author)
{
    printf("Which author's style should the tweets imitate?\n");
    for (int i = 0; i < NUM_AUTHORS; i++)
    {
        printf("  %d) %s\n", i + 1, AUTHORS[i].name);
    }
    int choice = 0;
    if (ask_int("Your choice: ", 1, NUM_AUTHORS, &choice) == EXIT_FAILURE)
    {
        return EXIT_FAILURE;
    }
    *author = &AUTHORS[choice - 1];
    return EXIT_SUCCESS;
}

/**
 * Asks whether some tweets should start with chosen words, and which.
 * Fills start_words[0..*num_chosen-1].
 */
static int choose_start_words(MarkovChain *chain, int num_tweets, int max_chars,
                              MarkovNode **start_words, int *num_chosen)
{
    *num_chosen = 0;
    bool wants = false;
    if (ask_yes_no("Do you want some tweets to start with a specific word? "
                   "(y/n): ", &wants) == EXIT_FAILURE)
    {
        return EXIT_FAILURE;
    }
    if (!wants)
    {
        return EXIT_SUCCESS;
    }
    int how_many = 1;
    if (num_tweets > 1 && ask_int("How many of the tweets? ", 1, num_tweets,
                                  &how_many) == EXIT_FAILURE)
    {
        return EXIT_FAILURE;
    }
    char prompt[MAX_LINE_LEN];
    for (int i = 0; i < how_many; i++)
    {
        snprintf(prompt, sizeof(prompt), "Start word for tweet %d: ", i + 1);
        if (ask_start_word(prompt, chain, max_chars, &start_words[i]) == EXIT_FAILURE)
        {
            return EXIT_FAILURE;
        }
        (*num_chosen)++;
    }
    return EXIT_SUCCESS;
}

/**
 * Asks whether to limit tweets by words or by characters, and the limit.
 * The unused limit is set to 0 (no limit).
 */
static int choose_limit(int *max_words, int *max_chars)
{
    printf("Limit tweet length by:\n  %d) number of words\n"
           "  %d) number of characters\n", LIMIT_BY_WORDS, LIMIT_BY_CHARS);
    int kind = 0;
    if (ask_int("Your choice: ", LIMIT_BY_WORDS, LIMIT_BY_CHARS, &kind) == EXIT_FAILURE)
    {
        return EXIT_FAILURE;
    }
    *max_words = 0;
    *max_chars = 0;
    if (kind == LIMIT_BY_WORDS)
    {
        return ask_int("Maximum number of words per tweet? ", MIN_WORDS_PER_TWEET,
                       MAX_WORDS_PER_TWEET, max_words);
    }
    return ask_int("Maximum number of characters per tweet? ", MIN_CHARS_PER_TWEET,
                   MAX_CHARS_PER_TWEET, max_chars);
}

/**
 * Random start word that fits within max_chars (any word if max_chars <= 0).
 * @return the word, or NULL if none was found.
 */
static MarkovNode *random_start_word(MarkovChain *chain, int max_chars)
{
    for (int i = 0; i < MAX_START_ATTEMPTS; i++)
    {
        MarkovNode *node = get_first_random_node(chain);
        if (node == NULL || max_chars <= 0 || utf8_length(node->data) <= (size_t) max_chars)
        {
            return node;
        }
    }
    return NULL;
}

/* ---------- command-line mode (used by the X bot) ---------- */

static void print_usage(void)
{
    fprintf(stderr,
        "Usage: tweets_generator                 (interactive questions)\n"
        "       tweets_generator --author KEY [--chars N | --words N]\n"
        "                        [--seed WORD]... [--random-seed N]\n"
        "  --author KEY       which author to imitate (see --list-authors)\n"
        "  --chars N          max characters per tweet (default %d)\n"
        "  --words N          max words per tweet instead of characters\n"
        "  --seed WORD        start word; may be given several times, the\n"
        "                     first usable one is used, else a random word\n"
        "  --random-seed N    fixed random seed, for repeatable output\n"
        "  --list-authors     print the author keys and exit\n"
        "Prints one tweet on stdout; notes go to stderr.\n", DEFAULT_CLI_CHARS);
}

static int parse_positive(const char *str, int min, int max, int *result)
{
    char *end = NULL;
    long value = strtol(str, &end, BASE_TEN);
    if (str[0] == '\0' || *end != '\0' || value < min || value > max)
    {
        return EXIT_FAILURE;
    }
    *result = (int) value;
    return EXIT_SUCCESS;
}

/**
 * Non-interactive mode: generates one tweet from the given options.
 * @return EXIT_SUCCESS, EXIT_FAILURE on errors, 2 on bad usage.
 */
static int run_cli(int argc, char *argv[])
{
    const Author *author = NULL;
    int max_words = 0;
    int max_chars = DEFAULT_CLI_CHARS;
    const char *seeds[MAX_CLI_SEEDS];
    int num_seeds = 0;
    unsigned int seed = (unsigned int) time(NULL);
    for (int i = 1; i < argc; i++)
    {
        const char *arg = argv[i];
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(arg, "--list-authors") == 0)
        {
            for (int a = 0; a < NUM_AUTHORS; a++)
            {
                printf("%-12s %s\n", AUTHORS[a].key, AUTHORS[a].name);
            }
            return EXIT_SUCCESS;
        }
        if (value == NULL)
        {
            print_usage();
            return 2;
        }
        i++;
        int number = 0;
        if (strcmp(arg, "--author") == 0)
        {
            for (int a = 0; a < NUM_AUTHORS; a++)
            {
                if (strcmp(value, AUTHORS[a].key) == 0)
                {
                    author = &AUTHORS[a];
                }
            }
            if (author == NULL)
            {
                fprintf(stderr, "Unknown author \"%s\" (see --list-authors)\n", value);
                return 2;
            }
        }
        else if (strcmp(arg, "--chars") == 0 &&
                 parse_positive(value, MIN_CHARS_PER_TWEET, MAX_CHARS_PER_TWEET,
                                &number) == EXIT_SUCCESS)
        {
            max_chars = number;
            max_words = 0;
        }
        else if (strcmp(arg, "--words") == 0 &&
                 parse_positive(value, MIN_WORDS_PER_TWEET, MAX_WORDS_PER_TWEET,
                                &number) == EXIT_SUCCESS)
        {
            max_words = number;
            max_chars = 0;
        }
        else if (strcmp(arg, "--seed") == 0 && num_seeds < MAX_CLI_SEEDS)
        {
            seeds[num_seeds++] = value;
        }
        else if (strcmp(arg, "--random-seed") == 0 &&
                 parse_positive(value, 0, INT_MAX, &number) == EXIT_SUCCESS)
        {
            seed = (unsigned int) number;
        }
        else
        {
            print_usage();
            return 2;
        }
    }
    if (author == NULL)
    {
        print_usage();
        return 2;
    }
    srand(seed);

    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "%s/%s", DATA_DIR, author->file_name);
    MarkovChain *chain = train_chain(path);
    if (chain == NULL)
    {
        return EXIT_FAILURE;
    }
    MarkovNode *first_node = NULL;
    for (int i = 0; i < num_seeds && first_node == NULL; i++)
    {
        const char *problem = check_start_word(chain, seeds[i], max_chars, &first_node);
        if (problem == NULL)
        {
            fprintf(stderr, "Starting with \"%s\"\n", seeds[i]);
        }
        else
        {
            fprintf(stderr, "Can't start with \"%s\": %s\n", seeds[i], problem);
        }
    }
    if (first_node == NULL)
    {
        first_node = random_start_word(chain, max_chars);
        fprintf(stderr, "Starting with a random word\n");
    }
    int result = EXIT_FAILURE;
    if (first_node == NULL)
    {
        fprintf(stderr, "Could not pick a word to start a tweet.\n");
    }
    else if (generate_tweet_limited(first_node, max_words, max_chars) == EXIT_FAILURE)
    {
        fprintf(stderr, ALLOCATION_ERROR_MESSAGE);
    }
    else
    {
        result = EXIT_SUCCESS;
    }
    free_database(&chain);
    return result;
}

/* ---------- interactive mode ---------- */

int main(int argc, char *argv[])
{
#ifdef _WIN32
    // the texts are UTF-8 (French accents, Hebrew); make the console agree
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    if (argc > 1)
    {
        return run_cli(argc, argv);
    }
    unsigned int const seed = (unsigned int) time(NULL);
    srand(seed);

    const Author *author = NULL;
    if (choose_author(&author) == EXIT_FAILURE)
    {
        return EXIT_FAILURE;
    }
    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "%s/%s", DATA_DIR, author->file_name);
    printf("Training on %s...\n", author->name);
    fflush(stdout);
    MarkovChain *chain = train_chain(path);
    if (chain == NULL)
    {
        return EXIT_FAILURE;
    }
    printf("Learned %d different words.\n\n", chain->database->size);

    int num_tweets = 0;
    int max_words = 0;
    int max_chars = 0;
    if (ask_int("How many tweets? ", 1, MAX_TWEETS, &num_tweets) == EXIT_FAILURE ||
        choose_limit(&max_words, &max_chars) == EXIT_FAILURE)
    {
        free_database(&chain);
        return EXIT_FAILURE;
    }

    MarkovNode **start_words = calloc((size_t) num_tweets, sizeof(MarkovNode *));
    if (start_words == NULL)
    {
        free_database(&chain);
        printf(ALLOCATION_ERROR_MESSAGE);
        return EXIT_FAILURE;
    }
    int num_chosen = 0;
    if (choose_start_words(chain, num_tweets, max_chars, start_words,
                           &num_chosen) == EXIT_FAILURE)
    {
        free(start_words);
        free_database(&chain);
        return EXIT_FAILURE;
    }

    printf("\n(seed %u)\n", seed);
    for (int i = 0; i < num_tweets; i++)
    {
        MarkovNode *first_node = i < num_chosen
            ? start_words[i] : random_start_word(chain, max_chars);
        if (first_node == NULL)
        {
            printf("Could not pick a word to start a tweet.\n");
            free(start_words);
            free_database(&chain);
            return EXIT_FAILURE;
        }
        printf("Tweet %d: ", i + 1);
        if (generate_tweet_limited(first_node, max_words, max_chars) == EXIT_FAILURE)
        {
            printf(ALLOCATION_ERROR_MESSAGE);
            free(start_words);
            free_database(&chain);
            return EXIT_FAILURE;
        }
    }
    free(start_words);
    free_database(&chain);
    return EXIT_SUCCESS;
}
