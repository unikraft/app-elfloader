/* SPDX-License-Identifier: BSD-3-Clause */
/* Copyright (c) 2026, Unikraft GmbH and The Unikraft Authors.
 * Licensed under the BSD-3-Clause License (the "License").
 * You may not use this file except in compliance with the License.
 */

#include <errno.h>
#include <limits.h>
#include <string.h>
#include <uk/alloc.h>
#include <uk/arch/limits.h>
#include <uk/test.h>

#include "elf_prog.h"

#define TEST_STACK_SIZE		(256 * 1024)
#define TEST_GUARD_SIZE		4096
#define TEST_MANY		16384

/* Builds the initial stack in a buffer and compares it with the arguments.
 * Returns the number of mistakes or a negative error code.
 */
static int build_stack(const char *argv0, const char **argv, const char **envp)
{
	struct elf_prog prog = { .name = "test", .entry = 1 };
	struct uk_alloc *a = uk_alloc_get_default();
	struct ukarch_ctx ctx = { 0 };
	__uptr base, *w;
	__u64 rnd[2] = { 0 };
	int argc, envc, i, rc, bad = 0;
	__u8 *buf;

	rc = elf_arg_env_count(&prog, argv0, &argc, argv, &envc, envp,
			       TEST_STACK_SIZE);
	if (rc)
		return rc;

	buf = uk_memalign(a, UKARCH_SP_ALIGN,
			  TEST_STACK_SIZE + TEST_GUARD_SIZE);
	if (!buf)
		return -ENOMEM;
	memset(buf, 0xa5, TEST_STACK_SIZE + TEST_GUARD_SIZE);
	base = (__uptr)buf + TEST_GUARD_SIZE;
	ctx.sp = base + TEST_STACK_SIZE;

	elf_ctx_init(&ctx, &prog, argv0, argc, argv, envc, envp, rnd);

	/* Everything lies in the upper three quarters of the stack */
	if (ctx.sp < base + TEST_STACK_SIZE / 4)
		bad++;
	for (i = 0; i < TEST_GUARD_SIZE + TEST_STACK_SIZE / 4; i++)
		if (buf[i] != 0xa5)
			bad++;

	/* Skip what ukarch_ctx_init() has pushed for the entry. The arguments
	 * start at the next aligned address.
	 */
	for (w = (__uptr *)ctx.sp; *w != prog.entry; w++)
		;
	w = (__uptr *)ALIGN_UP((__uptr)(w + 1), UKARCH_SP_ALIGN);

	if (*w++ != (__uptr)argc + !!argv0)
		bad++;
	if (argv0 && strcmp((const char *)*w++, argv0))
		bad++;
	for (i = 0; i < argc; i++)
		if (strcmp((const char *)*w++, argv[i]))
			bad++;
	if (*w++)
		bad++;
	for (i = 0; i < envc; i++)
		if (strcmp((const char *)*w++, envp[i]))
			bad++;
	if (*w++)
		bad++;

	uk_free(a, buf);
	return bad;
}

UK_TESTCASE(elfloader_stack, arguments_and_environment)
{
	const char *argv[] = { "one", "two", "three", NULL };
	const char *envp[] = { "A=1", "B=2", NULL };
	const char *none[] = { NULL };

	UK_TEST_EXPECT_ZERO(build_stack(NULL, argv, envp));
	UK_TEST_EXPECT_ZERO(build_stack("zero", argv, envp));
	UK_TEST_EXPECT_ZERO(build_stack("zero", none, none));
	UK_TEST_EXPECT_ZERO(build_stack("zero", NULL, NULL));
	UK_TEST_EXPECT_SNUM_EQ(build_stack(NULL, none, envp), -EINVAL);
	UK_TEST_EXPECT_SNUM_EQ(build_stack(NULL, NULL, envp), -EINVAL);
}

UK_TESTCASE(elfloader_stack, many_short_strings)
{
	struct uk_alloc *a = uk_alloc_get_default();
	const char *argv[] = { "one", NULL };
	const char **many;
	int i;

	many = uk_malloc(a, (2 * TEST_MANY + 1) * sizeof(*many));
	UK_TEST_ASSERT(many != NULL);
	for (i = 0; i < 2 * TEST_MANY; i++)
		many[i] = "x";
	many[2 * TEST_MANY] = NULL;

	/* The strings alone are far below the limit, the pointers are not */
	UK_TEST_EXPECT_SNUM_EQ(build_stack(NULL, many, NULL), -E2BIG);
	UK_TEST_EXPECT_SNUM_EQ(build_stack(NULL, argv, many), -E2BIG);

	many[TEST_MANY] = NULL;
	UK_TEST_EXPECT_ZERO(build_stack(NULL, many, NULL));
	UK_TEST_EXPECT_ZERO(build_stack("zero", argv, many));

	uk_free(a, many);
}

UK_TESTCASE(elfloader_stack, stack_smaller_than_arg_max)
{
	struct elf_prog prog = { .name = "test", .entry = 1 };
	struct uk_alloc *a = uk_alloc_get_default();
	const char *argv[] = { NULL, NULL };
	int argc, envc;
	char *text;

	text = uk_malloc(a, ARG_MAX + 1);
	UK_TEST_ASSERT(text != NULL);
	memset(text, 'x', ARG_MAX);
	text[ARG_MAX] = '\0';
	argv[0] = text;

	UK_TEST_EXPECT_SNUM_EQ(elf_arg_env_count(&prog, NULL, &argc, argv,
						 &envc, NULL, ARG_MAX),
			       -E2BIG);
	UK_TEST_EXPECT_ZERO(elf_arg_env_count(&prog, NULL, &argc, argv,
					      &envc, NULL, 4 * ARG_MAX));

	uk_free(a, text);
}

uk_testsuite_register(elfloader_stack, NULL);
