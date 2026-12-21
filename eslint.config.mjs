export default [
  {
    files: ['**/*.{js,mjs}'],
    rules: {
      'no-constant-condition': ['error', { checkLoops: false }],
      'no-dupe-args': 'error',
      'no-dupe-keys': 'error',
      'no-duplicate-case': 'error',
      'no-fallthrough': 'error',
      'no-unreachable': 'error',
      'no-unused-vars': ['error', { caughtErrors: 'none', args: 'none', ignoreRestSiblings: true }],
      'valid-typeof': 'error',
    },
  },
];
