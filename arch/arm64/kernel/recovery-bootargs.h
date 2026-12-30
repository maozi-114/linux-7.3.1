/* SPDX-License-Identifier: GPL-2.0-only */
/* Recovery policy is appended once, before the ordinary OF command-line scan. */
static int __init recovery_merge_bootargs(char *dst, size_t capacity,
					const char *loader, size_t length,
					const char *policy)
{
	size_t in = 0, out = 0, plen = strlen(policy);

	/* A DT string must contain exactly one terminating NUL. */
	if (!length || loader[length - 1] ||
	    memchr(loader, '\0', length - 1))
		return -EINVAL;
	while (in < length - 1) {
		size_t start, end;
		bool quoted = false;
		const char *key;
		size_t keylen;

		while (in < length - 1 && (loader[in] == ' ' || loader[in] == '\t'))
			in++;
		start = in;
		while (in < length - 1) {
			if (loader[in] == '"')
				quoted = !quoted;
			if (!quoted && (loader[in] == ' ' || loader[in] == '\t'))
				break;
			in++;
		}
		if (quoted)
			return -EINVAL;
		end = in;
		if (end == start)
			break;
		key = loader + start;
		keylen = end - start;
		/* next_arg() also accepts an entirely quoted argument. */
		if (*key == '"' && keylen >= 2 && key[keylen - 1] == '"') {
			key++;
			keylen -= 2;
		}
		/* A loader '--' would turn the appended policy into init argv. */
		if (keylen == 2 && !memcmp(key, "--", 2))
			return -EINVAL;
		if ((keylen >= 8 && !memcmp(key, "swiotlb=", 8)) ||
		    (keylen == 7 && !memcmp(key, "swiotlb", 7)))
			continue;
		if (out + !!out + end - start >= capacity)
			return -E2BIG;
		if (out)
			dst[out++] = ' ';
		memcpy(dst + out, loader + start, end - start);
		out += end - start;
	}
	if (!plen || out + !!out + plen >= capacity)
		return -E2BIG;
	if (out)
		dst[out++] = ' ';
	memcpy(dst + out, policy, plen + 1);
	return out + plen + 1;
}
