#include "markov_chain.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

int get_random_number(int max_number)
{
    // RAND_MAX can be as small as 32767 (it is on Windows), which is less
    // than the number of words, so combine two rand() calls when needed.
    if (max_number <= RAND_MAX)
    {
        return rand() % max_number;
    }
    unsigned long const big = (unsigned long) rand() * ((unsigned long) RAND_MAX + 1)
        + (unsigned long) rand();
    return (int) (big % (unsigned long) max_number);
}

#define HASH_INITIAL_CAPACITY 1024
#define FNV_OFFSET_BASIS 2166136261u
#define FNV_PRIME 16777619u

// FNV-1a string hash
static size_t hash_string(char const *str)
{
	unsigned int hash = FNV_OFFSET_BASIS;
	while (*str != '\0')
	{
		hash ^= (unsigned char) *str;
		hash *= FNV_PRIME;
		str++;
	}
	return hash;
}

// Returns the slot holding data_ptr, or the empty slot where it belongs.
static size_t find_slot(Node **table, size_t capacity, char const *data_ptr)
{
	size_t i = hash_string(data_ptr) & (capacity - 1);
	while (table[i] != NULL && strcmp(table[i]->data->data, data_ptr) != 0)
	{
		i = (i + 1) & (capacity - 1);
	}
	return i;
}

// Doubles the table (or creates it). Returns EXIT_SUCCESS / EXIT_FAILURE.
static int grow_table(MarkovChain *markov_chain)
{
	size_t const new_capacity = markov_chain->table_capacity == 0
		? HASH_INITIAL_CAPACITY : markov_chain->table_capacity * 2;
	Node **new_table = calloc(new_capacity, sizeof(Node *));
	if (new_table == NULL)
	{
		return EXIT_FAILURE;
	}
	for (Node *cur = markov_chain->database->first; cur != NULL; cur = cur->next)
	{
		new_table[find_slot(new_table, new_capacity, cur->data->data)] = cur;
	}
	free(markov_chain->table);
	markov_chain->table = new_table;
	markov_chain->table_capacity = new_capacity;
	return EXIT_SUCCESS;
}

Node* get_node_from_database(MarkovChain *markov_chain, char *data_ptr)
{
	if (data_ptr == NULL || markov_chain == NULL || markov_chain->database == NULL)
	{
	return NULL;
	}
	if (markov_chain->table != NULL)
	{
		return markov_chain->table[find_slot(markov_chain->table,
			markov_chain->table_capacity, data_ptr)];
	}
	// no table yet: fall back to scanning the list
	Node* ptr = markov_chain->database->first;
	while(ptr != NULL){
		if (strcmp(ptr->data->data, data_ptr) == 0)
		{
		return ptr;
		}
		ptr = ptr->next;
	}
	return NULL;
}



Node* add_to_database(MarkovChain *markov_chain, char *data_ptr)
{
	if (data_ptr == NULL || markov_chain == NULL || markov_chain->database == NULL)
	{
	return NULL;
	}
	Node* node = get_node_from_database(markov_chain, data_ptr);
	if (node)
	{
		return node;
	}
	// keep load factor <= 1/2 so probing stays short
	if ((size_t) (markov_chain->database->size + 1) * 2 > markov_chain->table_capacity)
	{
		if (grow_table(markov_chain) == EXIT_FAILURE)
		{
			return NULL;
		}
	}
	MarkovNode* m_node= malloc(sizeof(MarkovNode));
	if (m_node == NULL) {
		return NULL;
	}
	m_node->data = malloc (strlen(data_ptr)+1);
	if (m_node->data == NULL) {
		free(m_node);
		return NULL;
	}
	m_node->data = strcpy(m_node->data, data_ptr);
	m_node->length = 0;
	m_node->capacity = 0;
	m_node->total_frequency = 0;
	m_node->frequency_list = NULL;
	m_node->follower_index = NULL;
	m_node->follower_index_capacity = 0;
	if(add(markov_chain->database, m_node)==1){
		free(m_node->data);
		free(m_node);
		return NULL;
	}
	Node *const new_node = markov_chain->database->last;
	markov_chain->table[find_slot(markov_chain->table,
		markov_chain->table_capacity, data_ptr)] = new_node;
	return new_node;
}

#define FOLLOWER_INDEX_THRESHOLD 16 // below this many followers a linear scan is faster
#define INITIAL_FREQUENCY_CAPACITY 4

static size_t hash_pointer(const void *ptr)
{
	size_t h = (size_t) ptr;
	h ^= h >> 17;
	h *= (size_t) 0x9E3779B97F4A7C15ULL; // Fibonacci hashing mixes the low bits
	h ^= h >> 29;
	return h;
}

// Slot in node's follower index holding follower, or the empty slot where it belongs.
static int find_follower_slot(const MarkovNode *node, const MarkovNode *follower)
{
	int const mask = node->follower_index_capacity - 1;
	int slot = (int) (hash_pointer(follower) & (size_t) mask);
	while (node->follower_index[slot] != -1 &&
	       node->frequency_list[node->follower_index[slot]].markov_node != follower) {
		slot = (slot + 1) & mask;
	}
	return slot;
}

// (Re)builds the follower index so it is at most 1/2 full. EXIT_SUCCESS / EXIT_FAILURE.
static int rebuild_follower_index(MarkovNode *node)
{
	int capacity = FOLLOWER_INDEX_THRESHOLD * 4;
	while (capacity < (node->length + 1) * 2) {
		capacity *= 2;
	}
	int *index = malloc(sizeof(int) * (size_t) capacity);
	if (index == NULL) {
		return EXIT_FAILURE;
	}
	for (int i = 0; i < capacity; i++) {
		index[i] = -1;
	}
	free(node->follower_index);
	node->follower_index = index;
	node->follower_index_capacity = capacity;
	for (int i = 0; i < node->length; i++) {
		node->follower_index[find_follower_slot(node, node->frequency_list[i].markov_node)] = i;
	}
	return EXIT_SUCCESS;
}

int add_node_to_frequency_list(MarkovNode *first_node, MarkovNode *second_node) {
	if (first_node == NULL || second_node == NULL) {
		return EXIT_FAILURE;
	}
	// keep the index (once there is one) at most half full, including the new follower
	if (first_node->length >= FOLLOWER_INDEX_THRESHOLD &&
	    (first_node->length + 1) * 2 > first_node->follower_index_capacity) {
		if (rebuild_follower_index(first_node) == EXIT_FAILURE) {
			return EXIT_FAILURE;
		}
	}
	int slot = -1;
	if (first_node->follower_index != NULL) {
		slot = find_follower_slot(first_node, second_node);
		if (first_node->follower_index[slot] != -1) {
			first_node->frequency_list[first_node->follower_index[slot]].frequency++;
			first_node->total_frequency++;
			return EXIT_SUCCESS;
		}
	} else {
		for (int i = 0; i < first_node->length; i++) {
			if (second_node == first_node->frequency_list[i].markov_node) {
				first_node->frequency_list[i].frequency++;
				first_node->total_frequency++;
				return EXIT_SUCCESS;
			}
		}
	}
	if (first_node->length == first_node->capacity) {
		// grow by doubling: realloc copies the list, so +1 each time would be quadratic
		int const new_capacity = first_node->capacity == 0
			? INITIAL_FREQUENCY_CAPACITY : first_node->capacity * 2;
		MarkovNodeFrequency *tmp = realloc(first_node->frequency_list,
			sizeof(MarkovNodeFrequency) * (size_t) new_capacity);
		if (tmp == NULL) {
			return EXIT_FAILURE;
		}
		first_node->frequency_list = tmp;
		first_node->capacity = new_capacity;
	}
	first_node->frequency_list[first_node->length].markov_node = second_node;
	first_node->frequency_list[first_node->length].frequency = 1;
	if (slot != -1) {
		first_node->follower_index[slot] = first_node->length;
	}
	first_node->length++;
	first_node->total_frequency++;
	return EXIT_SUCCESS;
}

void free_database(MarkovChain ** ptr_chain) {
	if (ptr_chain != NULL && *ptr_chain != NULL) {
		free((*ptr_chain)->table);
		(*ptr_chain)->table = NULL;
		(*ptr_chain)->table_capacity = 0;
	}
	if (ptr_chain == NULL || *ptr_chain == NULL || (*ptr_chain)->database == NULL) {
		if (ptr_chain) {
			if (*ptr_chain) {
				free(*ptr_chain);
				*ptr_chain = NULL;
			}
		}
		return ;
	}
	MarkovChain* const ptr = *ptr_chain;
	Node* cur = ptr->database->first;
	while (cur) {
		Node* next = cur->next;
		free(cur->data->frequency_list);
		free(cur->data->follower_index);
		free(cur->data->data);
		free(cur->data);
		free(cur);
		cur = next;
	}
	free(ptr->database);
	free(*ptr_chain);
	*ptr_chain = NULL;
}

size_t utf8_length(const char *str) {
	size_t count = 0;
	for (; *str != '\0'; str++) {
		// count every byte except UTF-8 continuation bytes (10xxxxxx)
		if (((unsigned char) *str & 0xC0) != 0x80) {
			count++;
		}
	}
	return count;
}

bool end_with_dot(char* str) {
	if (str == NULL || strlen(str) == 0 ) {
		return false;
	}
	size_t len = strlen(str);
	// skip closing quotes/brackets, e.g. mine."  or  thee?'
	while (len > 1 && strchr("\"')", str[len - 1]) != NULL) {
		len--;
	}
	char const last = str[len - 1];
	return last == '.' || last == '?' || last == '!';
}

MarkovNode* get_first_random_node(MarkovChain *markov_chain) {
	if (markov_chain == NULL || markov_chain->database == NULL || markov_chain->database->size == 0) {
		return NULL;
	}
	int const len = markov_chain->database->size;
	Node* ptr = markov_chain->database->first;
	while (ptr) {
		if (!end_with_dot(ptr->data->data)) {
			break;
		}
		ptr = ptr->next;
	}
	if (ptr == NULL) {
		return NULL;
	}
	do  {
		ptr = markov_chain->database->first;
		int num = get_random_number(len);
		for (int i = 0; i < num; i++) {
			ptr = ptr->next;
		}
	} while (end_with_dot(ptr->data->data));
	return ptr->data;
}

MarkovNode* get_next_random_node(MarkovNode *cur_markov_node) {
	if (cur_markov_node == NULL || cur_markov_node->length == 0) {
		return NULL;
	}
	int num = get_random_number(cur_markov_node->total_frequency);
	int count = 0;
	int j = 0;
	while (count <= num) {
		count += cur_markov_node->frequency_list[j].frequency;
		j++;
	}
	return cur_markov_node->frequency_list[(j-1)].markov_node;
}

#define TWEET_ATTEMPTS 1000
#define INITIAL_WORD_CAPACITY 32

/**
 * Builds one random tweet into *words (grown with realloc as needed).
 * @return number of words, or -1 on allocation failure.
 */
static int build_tweet(MarkovNode *node, int max_words, int max_chars,
                       MarkovNode ***words, int *capacity) {
	int count = 0;
	size_t chars = 0;
	while (node && (max_words <= 0 || count < max_words)) {
		// words are joined by one space; the first word has none before it
		size_t const new_chars = chars + (count > 0 ? 1 : 0) + utf8_length(node->data);
		if (max_chars > 0 && new_chars > (size_t) max_chars) {
			break;
		}
		if (count == *capacity) {
			int const new_capacity = *capacity == 0 ? INITIAL_WORD_CAPACITY : *capacity * 2;
			MarkovNode **tmp = realloc(*words, sizeof(MarkovNode *) * (size_t) new_capacity);
			if (tmp == NULL) {
				return -1;
			}
			*words = tmp;
			*capacity = new_capacity;
		}
		(*words)[count++] = node;
		chars = new_chars;
		node = get_next_random_node(node);
	}
	return count;
}

static void print_words(MarkovNode **words, int count) {
	for (int i = 0; i < count; i++) {
		printf(i == 0 ? "%s" : " %s", words[i]->data);
	}
	printf("\n");
}

int generate_tweet_limited(MarkovNode *first_node, int max_words, int max_chars) {
	if (!first_node) {
		return EXIT_FAILURE;
	}
	MarkovNode **words = NULL, **fallback = NULL;
	int capacity = 0, fallback_capacity = 0, fallback_count = 0;
	int result = EXIT_FAILURE;
	for (int attempt = 0; attempt < TWEET_ATTEMPTS; attempt++) {
		int const count = build_tweet(first_node, max_words, max_chars, &words, &capacity);
		if (count < 0) {
			goto cleanup;
		}
		if (count > 0 && end_with_dot(words[count - 1]->data)) {
			print_words(words, count); // ends on a whole sentence
			result = EXIT_SUCCESS;
			goto cleanup;
		}
		if (attempt == 0) {
			// keep the first try in case no try ends on a sentence
			MarkovNode **tmp = words;
			words = fallback;
			fallback = tmp;
			fallback_count = count;
			int const tmp_capacity = capacity;
			capacity = fallback_capacity;
			fallback_capacity = tmp_capacity;
		}
	}
	// no try ended on a sentence: cut back to the last finished sentence, if any
	for (int i = fallback_count - 1; i > 0; i--) {
		if (end_with_dot(fallback[i - 1]->data)) {
			fallback_count = i;
			break;
		}
	}
	print_words(fallback, fallback_count);
	result = EXIT_SUCCESS;
cleanup:
	free(words);
	free(fallback);
	return result;
}