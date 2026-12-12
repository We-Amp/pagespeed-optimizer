import { describe, expect, it } from 'vitest';
import { parseDeprecatedFilterNotes } from '../../scripts/lib/reference-parsers.mjs';

describe('parseDeprecatedFilterNotes', () => {
  it('returns the filters listed in kDeprecatedFilterNotes', () => {
    const src = `
const struct {
  RewriteOptions::Filter filter;
  const char* note;
} kDeprecatedFilterNotes[] = {
    // a comment
    {RewriteOptions::kInsertGA,
     "Filter 'insert_ga' is deprecated "
     "and has no effect."},
    {RewriteOptions::kMobilize, "Filter 'mobilize' is deprecated."},
};
`;
    expect(parseDeprecatedFilterNotes(src)).toEqual(['kInsertGA', 'kMobilize']);
  });

  it('returns an empty list when the array is absent', () => {
    expect(parseDeprecatedFilterNotes('int x;')).toEqual([]);
  });
});
