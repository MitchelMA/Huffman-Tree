#ifndef HUFFMANTREE_HELPERS_H
#define HUFFMANTREE_HELPERS_H

#define EXPECT(_EXPECTED_EXPR, _EXIT, _MESSAGE) \
    do {\
        if (!(_EXPECTED_EXPR)) {\
            fprintf(stderr, (_MESSAGE));\
            return _EXIT;\
        }\
    } while (0)

#define EXPECT_NO_EXIT(_EXPECTED_EXPR, _MESSAGE) \
        do {\
        if (!(_EXPECTED_EXPR))\
            fprintf(stderr, (_MESSAGE));\
    } while (0)


#endif //HUFFMANTREE_HELPERS_H
