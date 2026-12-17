/* HFeasy

Copyright (c) 2026 Luis Alves

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include "hfeasy.h"


/*
 * Parses "+ok=<w1>,<w2>,..." or "+ERR=<number>" in place.
 *
 * Returns:
 *   >= 0                    number of words stored in words[] (status ok)
 *   < 0, != BAD_RESPONSE    the (negative) error number (status ERR)
 *   HFEASY_AT_BAD_RESPONSE  malformed response
 *
 * words[] point into ans, which is modified (commas become '\0').
 * Empty fields are kept as "" so word positions stay stable.
 * Unused entries up to max_words are set to NULL, including on errors.
 */
int hfeasy_parse_at_response(char *ans, char *words[], int max_words)
{
	char *status, *body, *next, *end;
	size_t len, status_len;
	long err;
	int i, n = 0;

	if (words != NULL) {
		for (i = 0; i < max_words; i++)
			words[i] = NULL;
	}


    u_printf("Parsing response: %s\n", ans);

	if (ans == NULL || ans[0] != '+')
		return HFEASY_AT_BAD_RESPONSE;

	/* drop trailing CR/LF, if any */
	len = strlen(ans);
	while (len > 0 && (ans[len - 1] == '\r' || ans[len - 1] == '\n'))
		ans[--len] = '\0';

	/* status is between '+' and '=' (or the end, for a bare "+ok") */
	status = ans + 1;
	status_len = strcspn(status, "=");
	body = (status[status_len] == '=') ? status + status_len + 1 : NULL;

    u_printf("Status: %.*s\n", (int)status_len, status);

	if (status_len == 3 && strncasecmp(status, "ERR", 3) == 0) {
		u_printf("Parsing error response: %s\n", body);
		if (body == NULL || *body == '\0')
			return HFEASY_AT_BAD_RESPONSE;
		err = strtol(body, &end, 10);
		if (end == body || *end != '\0' || err == 0 ||
		    err > INT_MAX || err <= INT_MIN)
			return HFEASY_AT_BAD_RESPONSE;
		return (int)(err > 0 ? -err : err);   /* always negative */
	}

    u_printf("Parsing OK response: %s\n", body);

	if (status_len != 2 || strncasecmp(status, "ok", 2) != 0)
		return HFEASY_AT_BAD_RESPONSE;

	if (body == NULL || *body == '\0' || words == NULL)
		return 0;


	while (n < max_words) {
		words[n++] = body;
        u_printf("Word %d: %s\n", n-1, words[n-1]);
		next = strchr(body, ',');
		if (next == NULL)
			break;
		*next++ = '\0';       /* also terminates the last word when max_words is hit */
		body = next;
	}
	return n;
}
