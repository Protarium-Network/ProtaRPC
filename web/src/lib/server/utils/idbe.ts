import { createDecipheriv } from 'node:crypto';
import { request } from 'node:https';
import { rootCertificates } from 'node:tls';
import sharp from 'sharp';
import { NINTENDO_CA } from './nintendo-ca';
import { decodeTga } from './tga';
import { normaliseTitleId } from './titles';

// https://nintendo-wiki.pretendo.network/docs/idbe#languages
export type Region =
	'ja' | 'en' | 'fr' | 'de' | 'it' | 'es' | 'zh-Hans' | 'ko' | 'nl' | 'pt' | 'ru' | 'zh-Hant';

export const REGION_INDEX: Record<Region, number> = {
	ja: 0,
	en: 1,
	fr: 2,
	de: 3,
	it: 4,
	es: 5,
	'zh-Hans': 6,
	ko: 7,
	nl: 8,
	pt: 9,
	ru: 10,
	'zh-Hant': 11
};

export interface WiiUTitleText {
	language: number;
	shortName: string;
	longName: string;
	publisher: string;
}

export interface WiiUTitleData {
	texts: WiiUTitleText[];
	png: Buffer;
}

const hexToBytes = (hex: string) => new Uint8Array(hex.match(/../g)!.map((b) => parseInt(b, 16)));

// https://nintendo-wiki.pretendo.network/docs/idbe#file-format
const IV = hexToBytes('a46987ae47d82bb4fa8abc0450285fa4');

const KEYS = [
	'4ab9a40e146975a84bb1b4f3ecefc47b',
	'90a0bb1e0e864ae87d13a6a03d28c9b8',
	'ffbb57c14e98ec6975b384fcf40786b5',
	'80923799b41f36a6a75fb8b48c95f66f'
].map(hexToBytes);

// https://nintendo-wiki.pretendo.network/docs/idbe#languages
const TEXT_START = 0x50;
const TEXT_BLOCK = 0x200;
const ICON_OFFSET = 0x2050;
const TGA_TRAILER = 4;

export async function tgaToPng(tga: Uint8Array): Promise<Buffer> {
	const { width, height, rgba } = decodeTga(tga);

	return sharp(rgba, { raw: { width, height, channels: 4 } })
		.png()
		.toBuffer();
}

const readText = (buf: Uint8Array, start: number, len: number) =>
	new TextDecoder('utf-16be')
		.decode(buf.subarray(start, start + len))
		.split('\0')[0]
		.trim();

function readAllTexts(plain: Uint8Array): WiiUTitleText[] {
	const texts: WiiUTitleText[] = [];
	for (const language of Object.values(REGION_INDEX)) {
		const block = TEXT_START + language * TEXT_BLOCK;
		const shortName = readText(plain, block, 0x80);

		if (!shortName) continue;

		texts.push({
			language,
			shortName,
			longName: readText(plain, block + 0x80, 0x100),
			publisher: readText(plain, block + 0x180, 0x80)
		});
	}

	return texts;
}

// pin ca cert (ref nintendo-ca)
function nintendoFetch(url: string): Promise<{ status: number; statusText: string; body: Buffer }> {
	return new Promise((resolve, reject) => {
		const req = request(url, { ca: [...rootCertificates, NINTENDO_CA] }, (res) => {
			const chunks: Buffer[] = [];
			res.on('data', (chunk: Buffer) => chunks.push(chunk));
			res.on('end', () =>
				resolve({
					status: res.statusCode ?? 0,
					statusText: res.statusMessage ?? '',
					body: Buffer.concat(chunks)
				})
			);
		});
		req.on('error', reject);
		req.end();
	});
}

// big thanks to the pretendo wiki for showing how to get icon and name data from idbe
// https://nintendo-wiki.pretendo.network/docs/idbe
export async function fetchFromNintendo(titleId: string): Promise<WiiUTitleData | null> {
	const id = normaliseTitleId(titleId);
	// first two digits of the lower half of the id (the wiki says 10 always works too)
	const url = `https://idbe-wup.cdn.nintendo.net/icondata/${id.slice(8, 10)}/${id}.idbe`;

	const { status, statusText, body } = await nintendoFetch(url);

	// for some reason games have returned 403 before....
	if (status === 404 || status === 403) return null;
	if (status < 200 || status >= 300)
		throw new Error(`IDBE request failed: ${status} ${statusText}`);
	const file = new Uint8Array(body);

	const decipher = createDecipheriv('aes-128-cbc', KEYS[file[1]], IV);
	decipher.setAutoPadding(false);
	const plain = Buffer.concat([decipher.update(file.subarray(2)), decipher.final()]);

	const tga = plain.subarray(ICON_OFFSET, plain.byteLength - TGA_TRAILER);
	return { texts: readAllTexts(plain), png: await tgaToPng(tga) };
}
