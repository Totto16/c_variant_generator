import eslint from '@eslint/js'
import { dirname } from 'node:path'
import { fileURLToPath } from 'node:url'
import tseslint from 'typescript-eslint'

const __filename = fileURLToPath(import.meta.url)
const __dirname = dirname(__filename)

export default [
	{
		plugins: {
			tseslint: tseslint.plugin,
			eslint: eslint,
		},
	},
	{
		settings: {
			'import/resolver': {
				typescript: {
					project: ['tsconfig.json'],
				},
			},
		},
	},
	{
		ignores: ['build/**', 'eslint.config.ts', 'subprojects'],
	},
	eslint.configs.recommended,
	...tseslint.configs.strictTypeChecked,
	...tseslint.configs.stylisticTypeChecked,
	...tseslint.configs.recommendedTypeChecked,
	{
		languageOptions: {
			parserOptions: {
				project: './tsconfig.json',
				tsconfigRootDir: __dirname,
				warnOnUnsupportedTypeScriptVersion: true,
			},
		},
	},
	{
		rules: {
			'@typescript-eslint/no-unused-vars': [
				'error',
				{
					args: 'all',
					argsIgnorePattern: '^_',
					caughtErrors: 'all',
					caughtErrorsIgnorePattern: '^_',
					destructuredArrayIgnorePattern: '^_',
					varsIgnorePattern: '^_',
					ignoreRestSiblings: true,
				},
			],
			'@typescript-eslint/no-non-null-assertion': ['error'],
			curly: ['error', 'all'],
			'@typescript-eslint/explicit-function-return-type': 'error',
			'@typescript-eslint/consistent-type-exports': 'error',
			'@typescript-eslint/consistent-type-imports': 'error',
			'@typescript-eslint/prefer-nullish-coalescing': 'off',
			camelcase: [
				'error',
				{
					properties: 'always',
					ignoreDestructuring: false,
					ignoreImports: false,
					ignoreGlobals: false,
					allow: ['snake_case', '__brand_tag_never_use'],
				},
			],
			'@typescript-eslint/no-unnecessary-type-annotations': 'off',
		},
	},
	{
		files: ['src/*.ts', 'index.ts'],
		languageOptions: {
			parserOptions: {
				project: './tsconfig.json',
				tsconfigRootDir: __dirname,
			},
		},
	},
]
