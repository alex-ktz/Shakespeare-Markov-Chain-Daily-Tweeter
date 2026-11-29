#ifndef _MARKOV_CHAIN_H_
#define _MARKOV_CHAIN_H_

#include "linked_list.h"
#include <stdio.h>  // For printf(), sscanf()
#include <stdlib.h> // For malloc()
#include <stdbool.h> // for bool

//Don't change the macros!
#define ALLOCATION_ERROR_MESSAGE "Allocation failure: Failed to allocate"\
            "new memory\n"


typedef struct MarkovChain{
    LinkedList *database;
    // hash table index over database for fast word lookup (open addressing,
    // linear probing). Allocate the chain with calloc so these start at 0;
    // the table is created on the first add_to_database call.
    Node **table;
    size_t table_capacity; // always a power of 2 (or 0 before first use)
} MarkovChain;

typedef struct MarkovNode{
    char *data;
    struct MarkovNodeFrequency *frequency_list;
    int length;
    int capacity;        // allocated size of frequency_list (grows by doubling)
    int total_frequency; // sum of all frequencies, so picking a next word needn't add them up
    // Hash index over frequency_list (open addressing on the follower's
    // pointer), built once a word has many followers. Each slot holds an
    // index into frequency_list, or -1 if empty. NULL while the list is short.
    int *follower_index;
    int follower_index_capacity; // power of 2
} MarkovNode;

typedef struct MarkovNodeFrequency{
    struct MarkovNode *markov_node;
    int frequency;
    // any other fields you need
} MarkovNodeFrequency;

bool end_with_dot(char* str);

/**
 * Number of characters (not bytes) in a UTF-8 string, so é or א count as 1.
 */
size_t utf8_length(const char *str);

/**
* Check if data_ptr is in database. If so, return the Node wrapping it in
 * the markov_chain, otherwise return NULL.
 * @param markov_chain the chain to look in its database
 * @param data_ptr the data to look for
 * @return Pointer to the Node wrapping given data, NULL if state not in
 * database.
 */
Node* get_node_from_database(MarkovChain *markov_chain, char *data_ptr);

/**
* If data_ptr in markov_chain, return it's node. Otherwise, create new
 * node, add to end of markov_chain's database and return it.
 * @param markov_chain the chain to look in its database
 * @param data_ptr the data to look for
 * @return Node wrapping given data_ptr in given chain's database,
 * returns NULL in case of memory allocation failure.
 */
Node* add_to_database(MarkovChain *markov_chain, char *data_ptr);


/**
 * Add the second markov_node to the frequency list of the first markov_node.
 * If already in list, update it's occurrence frequency value.
 * @param first_node
 * @param second_node
 * @return success/failure: 0 if the process was successful, 1 if in
 * case of allocation error.
 */
int add_node_to_frequency_list(MarkovNode *first_node, MarkovNode *second_node);

/**
 * Free markov_chain and all of it's content from memory
 * @param markov_chain markov_chain to free
 */
void free_database(MarkovChain ** ptr_chain);

/**
 * Get one random MarkovNode from the given markov_chain's database.
 * @param markov_chain
 * @return the random MarkovNode
 */
MarkovNode* get_first_random_node(MarkovChain *markov_chain);

/**
 * Choose randomly the next MarkovNode, depend on it's occurrence frequency.
 * @param cur_markov_node current MarkovNode
 * @return the next random MarkovNode
 */
MarkovNode* get_next_random_node(MarkovNode *cur_markov_node);

/**
 * Generates and prints a random tweet starting at first_node.
 * The limit can be on words, on characters, or both.
 * The character count is the tweet text itself: the words joined by single
 * spaces. Words are never cut and the limit is never exceeded.
 * Tries up to 1000 random tweets and prints the first one that ends a
 * sentence (. ? !). If none does, prints the first try cut back to its last
 * finished sentence, or the whole first try if it has no sentence end.
 * A limit <= 0 means "no limit".
 * @param first_node markov_node to start with
 * @param max_words maximum number of words, or <= 0 for no word limit
 * @param max_chars maximum number of characters, or <= 0 for no char limit
 * @return EXIT_SUCCESS, or EXIT_FAILURE on allocation failure / NULL node
 */
int generate_tweet_limited(MarkovNode *first_node, int max_words, int max_chars);


#endif /* _MARKOV_CHAIN_H_ */
