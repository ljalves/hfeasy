#ifndef _UTILS_H_
#define _UTILS_H_


#define HFEASY_AT_BAD_RESPONSE  INT_MIN   /* malformed response */

int hfeasy_parse_at_response(char *ans, char *words[], int max_words);

#endif /* _UTILS_H_ */
