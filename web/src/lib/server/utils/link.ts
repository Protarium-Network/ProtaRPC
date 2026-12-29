import { createHash, randomBytes, randomInt } from 'node:crypto';

// im doing this because im not sure how the wii u distinguses i l 1 0 o etc?
export const linkCharacters = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789';

// unicode for the wii u symbols respectively (incl stars)
// ♠ ♡ ♢ ♣ ♤ ♥ ♦ ♧ ★ ☆
export const linkSymbols = [
	'\u2660',
	'\u2661',
	'\u2662',
	'\u2663',
	'\u2664',
	'\u2665',
	'\u2666',
	'\u2667',
	'\u2605',
	'\u2606'
];

export type CodeType = 'symbols' | 'char';
export const CODE_LENGTH = 6;

export function generateCode(type: CodeType = 'char', length: number = CODE_LENGTH): string {
	let code = '';
	if (type == 'char') {
		for (let i = 0; i < length; i++) code += linkCharacters[randomInt(linkCharacters.length)];
	} else {
		for (let i = 0; i < length; i++) code += linkSymbols[randomInt(linkSymbols.length)];
	}
	return code;
}

export const formatCode = (code: string) => `${code.slice(0, 3)}-${code.slice(3)}`;
export const normaliseCode = (input: string) => input.toUpperCase().replace(/[^A-Z0-9]/g, '');
export const normaliseSymbolCode = (input: string) =>
	Array.from(input)
		.filter((c) => linkSymbols.includes(c))
		.join('');

export const normalise = (input: string, type: CodeType) =>
	type === 'symbols' ? normaliseSymbolCode(input) : normaliseCode(input);

export const newSecret = () => randomBytes(32).toString('base64url');
export const hash = (value: string) => createHash('sha256').update(value).digest('hex');
