#include <stdio.h>

int src[1024],dst[1024];

int address32;

main()
{
int i;

    printf("Starting dba tests\n");

	/* freeze */
	ctask(-1, 7);
	sleep(2);

	i = testnop(src,dst, 20);
	printf("test nop %d ms\n", i);
	i = testrr(src,dst, 20);
	printf("test r->r %d ms\n", i);
	i = testrm(src, dst, 20);
	printf("test r->[aN] %d ms\n", i);
	i = testmm(src, dst, 20);
	printf("test [aN]->[aM] %d ms\n", i);
	i = testrm32(src, dst, 20);
	printf("test r->addr32 %d ms\n", i);
	i = testmm32(src, dst, 20);
	printf("test [aN]->addr32 %d ms\n", i);

	ctask(-1, 8);
}
