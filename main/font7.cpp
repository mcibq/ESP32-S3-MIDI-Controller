#include "font7.h"
#include <ctype.h>
int font_get_index(char c)
{
    c = (char)toupper((unsigned char)c);

    if (c == ' ')
        return 0;

    if (c >= '0' && c <= '9')
        return 1 + c - '0';

    if (c >= 'A' && c <= 'Z')
        return 11 + c - 'A';

    if (c == ':') return 37;
    if (c == '=') return 38;
    if (c == '-') return 39;
    if (c == '.') return 40;

    return 0;
}