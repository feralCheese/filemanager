// fm_lh1 - LHA -lh1- decoder. See fm_lh1.h. A close port of lhasa's
// lib/lh1_decoder.c: the node table is kept ordered by frequency, nodes
// of equal frequency form groups, and a decoded code's leaf is moved to
// the front of its group and incremented, walking up to the root.
#include "fm_lh1.h"
#include "fm_provider.h"

#define LEAF 0x8000
#define CHILD 0x7FFF
#define NCODES FM_LH1_CODES
#define NNODES FM_LH1_NODES
#define REORDER_LIMIT (32 * 1024) // root frequency that triggers a rebuild

// Number of offset codes of 3, 4, ... 8 bits (the fixed offset code).
static const UBYTE offset_fdist[6] = { 1, 3, 8, 12, 24, 16 };

static UWORD alloc_group(struct fm_lh1 *d) {
	return d->groups[d->num_groups++];
}

static void free_group(struct fm_lh1 *d, UWORD group) {
	d->groups[--d->num_groups] = group;
}

static void init_groups(struct fm_lh1 *d) {
	UWORD i;

	for (i = 0; i < NNODES; i++)
		d->groups[i] = i;
	d->num_groups = 0;
}

// Leaves at the end of the table, then branch nodes up to the root.
static void init_tree(struct fm_lh1 *d) {
	int node_index = NNODES - 1, i;
	UWORD child = NNODES - 1, leaf_group = alloc_group(d);

	for (i = 0; i < NCODES; i++) {
		struct fm_lh1_node *n = &d->nodes[node_index];

		n->child = (UWORD)(i | LEAF);
		n->freq = 1;
		n->group = leaf_group;
		d->group_leader[leaf_group] = (UWORD)node_index;
		d->leaf_nodes[i] = (UWORD)node_index;
		node_index--;
	}
	while (node_index >= 0) {
		struct fm_lh1_node *n = &d->nodes[node_index];

		n->child = child;
		d->nodes[child].parent = (UWORD)node_index;
		d->nodes[child - 1].parent = (UWORD)node_index;
		n->freq = (UWORD)(d->nodes[child].freq + d->nodes[child - 1].freq);
		if (n->freq == d->nodes[node_index + 1].freq)
			n->group = d->nodes[node_index + 1].group;
		else
			n->group = alloc_group(d);
		d->group_leader[n->group] = (UWORD)node_index;
		node_index--;
		child -= 2;
	}
}

static void init_offset_table(struct fm_lh1 *d) {
	unsigned int i, j, k, code = 0, offset = 0;

	for (i = 0; i < 6; i++) {
		unsigned int len = i + 3, iterbit = 1U << (8 - len);

		for (j = 0; j < offset_fdist[i]; j++) {
			for (k = 0; k < iterbit; k++)
				d->offset_lookup[code | k] = (UBYTE)offset;
			d->offset_lengths[offset] = (UBYTE)len;
			code += iterbit;
			offset++;
		}
	}
}

void fm_lh1_begin(struct fm_lh1 *s, fm_lz5_src src, void *ctx) {
	int i;

	fm_bits_init(&s->in, src, ctx);
	init_groups(s);
	init_tree(s);
	init_offset_table(s);
	for (i = 0; i < 4096; i++)
		s->ring[i] = 0x20;
	s->ringpos = 0;
	s->copyleft = 0;
}

// Swap node_index with the leader of its group (the leftmost node of
// equal frequency); returns the node's new index.
static UWORD make_group_leader(struct fm_lh1 *d, UWORD node_index) {
	struct fm_lh1_node *node, *leader;
	UWORD leader_index = d->group_leader[d->nodes[node_index].group], tmp;

	if (leader_index == node_index)
		return node_index;
	node = &d->nodes[node_index];
	leader = &d->nodes[leader_index];
	tmp = leader->child;
	leader->child = node->child;
	node->child = tmp;
	if (node->child & LEAF) {
		d->leaf_nodes[node->child & CHILD] = node_index;
	} else {
		d->nodes[node->child].parent = node_index;
		d->nodes[node->child - 1].parent = node_index;
	}
	if (leader->child & LEAF) {
		d->leaf_nodes[leader->child & CHILD] = leader_index;
	} else {
		d->nodes[leader->child].parent = leader_index;
		d->nodes[leader->child - 1].parent = leader_index;
	}
	return leader_index;
}

static void increment_node_freq(struct fm_lh1 *d, UWORD node_index) {
	struct fm_lh1_node *node = &d->nodes[node_index];
	struct fm_lh1_node *other = &d->nodes[node_index - 1];

	node->freq++;
	if (node_index < NNODES - 1
	    && node->group == d->nodes[node_index + 1].group) {
		// It leaves a group of several: the next node leads it now.
		d->group_leader[node->group]++;
		if (node->freq == other->freq) {
			node->group = other->group;
		} else {
			node->group = alloc_group(d);
			d->group_leader[node->group] = node_index;
		}
	} else if (node->freq == other->freq) {
		free_group(d, node->group);
		node->group = other->group;
	}
}

// Rebuild the tree from the leaves with halved frequencies.
static void reconstruct_tree(struct fm_lh1 *d) {
	int i, li, child;
	UWORD group;

	li = 0;
	for (i = 0; i < NNODES; i++) {
		if (d->nodes[i].child & LEAF) {
			d->nodes[li].child = d->nodes[i].child;
			d->nodes[li].freq = (UWORD)((d->nodes[i].freq + 1) / 2);
			li++;
		}
	}
	li = NCODES - 1; // leaves are nodes[0..NCODES-1] now
	child = NNODES - 1;
	i = NNODES - 1;
	while (i >= 0) {
		unsigned int freq;

		while (child - i < 2) {
			d->nodes[i] = d->nodes[li];
			d->leaf_nodes[d->nodes[li].child & CHILD] = (UWORD)i;
			i--;
			li--;
		}
		freq = (unsigned int)d->nodes[child].freq
		       + d->nodes[child - 1].freq;
		while (li >= 0 && freq >= d->nodes[li].freq) {
			d->nodes[i] = d->nodes[li];
			d->leaf_nodes[d->nodes[li].child & CHILD] = (UWORD)i;
			i--;
			li--;
		}
		d->nodes[i].child = (UWORD)child;
		d->nodes[i].freq = (UWORD)freq;
		d->nodes[child].parent = (UWORD)i;
		d->nodes[child - 1].parent = (UWORD)i;
		i--;
		child -= 2;
	}
	init_groups(d);
	group = alloc_group(d);
	d->nodes[0].group = group;
	d->group_leader[group] = 0;
	for (i = 1; i < NNODES; i++) {
		if (d->nodes[i].freq == d->nodes[i - 1].freq) {
			d->nodes[i].group = d->nodes[i - 1].group;
		} else {
			group = alloc_group(d);
			d->nodes[i].group = group;
			d->group_leader[group] = (UWORD)i;
		}
	}
}

static void increment_for_code(struct fm_lh1 *d, UWORD code) {
	UWORD node_index;

	if (d->nodes[0].freq >= REORDER_LIMIT)
		reconstruct_tree(d);
	d->nodes[0].freq++;
	node_index = d->leaf_nodes[code];
	while (node_index != 0) {
		node_index = make_group_leader(d, node_index);
		increment_node_freq(d, node_index);
		node_index = d->nodes[node_index].parent;
	}
}

static int read_code(struct fm_lh1 *d) {
	struct fm_bits *b = &d->in;
	UWORD node = 0, code;
	int steps = 0;

	while (!(d->nodes[node].child & LEAF)) {
		if (b->nbits == 0 && fm_bits_fill(b, 1))
			return -1;
		node = (UWORD)(d->nodes[node].child - (UWORD)(b->cache >> 31));
		b->cache <<= 1;
		b->nbits--;
		if (++steps > NNODES || node >= NNODES)
			return -1; // a damaged tree cannot happen; be safe
	}
	code = d->nodes[node].child & CHILD;
	increment_for_code(d, code);
	return code;
}

int fm_lh1_run(struct fm_lh1 *s, UBYTE *dst, ULONG want) {
	ULONG n = 0;

	while (n < want) {
		int code;

		if (s->in.err < 0)
			return s->in.err;
		if (s->copyleft) {
			ULONG k = want - n;
			UWORD pos = s->copypos;

			if (k > s->copyleft)
				k = s->copyleft;
			s->copyleft = (UWORD)(s->copyleft - k);
			while (k--) {
				UBYTE c = s->ring[pos];

				pos = (pos + 1) & 4095;
				dst[n++] = c;
				s->ring[s->ringpos] = c;
				s->ringpos = (s->ringpos + 1) & 4095;
			}
			s->copypos = pos;
			continue;
		}
		code = read_code(s);
		if (code < 0) {
			if (n > 0 && s->in.err == FM_ERR_BADARCHIVE)
				return (int)n; // end of data; size decides
			return s->in.err < 0 ? s->in.err : FM_ERR_BADARCHIVE;
		}
		if (code < 256) {
			dst[n++] = (UBYTE)code;
			s->ring[s->ringpos] = (UBYTE)code;
			s->ringpos = (s->ringpos + 1) & 4095;
		} else {
			int future = fm_bits_peek(&s->in, 8), low;
			unsigned int offset;

			if (future < 0)
				return s->in.err;
			offset = s->offset_lookup[future];
			fm_bits_get(&s->in, s->offset_lengths[offset]);
			low = fm_bits_get(&s->in, 6);
			if (low < 0)
				return s->in.err;
			offset = (offset << 6) | (unsigned int)low;
			s->copypos = (UWORD)((s->ringpos - offset + 4096 - 1)
					     & 4095);
			s->copyleft = (UWORD)(code - 256 + 3);
		}
	}
	return (int)n;
}
