import ts from 'typescript';

export default {
  // Use the installed TypeScript compiler in-process so the test runner also works with restricted process pipes.
  esbuild: false,
  resolve: { preserveSymlinks: true },
  // tests/logo.test.ts reads the master logo from docs/design/qafl-logo.
  server: { fs: { allow: ['..'] } },
  plugins: [{
    name: 'qafl-test-typescript',
    transform(source, id) {
      if (!id.endsWith('.ts') || id.includes('/node_modules/')) return;
      const { outputText, sourceMapText } = ts.transpileModule(source, {
        fileName: id,
        compilerOptions: { module: ts.ModuleKind.ESNext, target: ts.ScriptTarget.ES2022, sourceMap: true },
      });
      return { code: outputText, map: sourceMapText ?? null };
    },
  }],
  // Stylesheets load as text so tests/tokens.test.ts can check the colours.
  test: { pool: 'threads', maxWorkers: 2, css: { include: [/tokens\.css/] } },
};
