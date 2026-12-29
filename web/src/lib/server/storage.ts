import { randomUUID } from 'node:crypto';
import { mkdir, readFile, rename, writeFile } from 'node:fs/promises';
import { dirname, join, resolve } from 'node:path';
import { GetObjectCommand, PutObjectCommand, S3Client } from '@aws-sdk/client-s3';

const { R2_CLIENT_ID, R2_BUCKET_NAME, AWS_ACCESS_KEY_ID, AWS_SECRET_ACCESS_KEY } = process.env;
const ICON_DIR = resolve(process.env.ICON_DIR || 'data/icons');

// Icons go to a folder on disk, unless Cloudflare R2 is fully configured.
const s3 =
	R2_CLIENT_ID && R2_BUCKET_NAME && AWS_ACCESS_KEY_ID && AWS_SECRET_ACCESS_KEY
		? new S3Client({
				region: 'auto',
				endpoint: `https://${R2_CLIENT_ID}.r2.cloudflarestorage.com`,
				forcePathStyle: true,
				credentials: { accessKeyId: AWS_ACCESS_KEY_ID, secretAccessKey: AWS_SECRET_ACCESS_KEY }
			})
		: null;

function iconPath(key: string) {
	if (!/^[a-z]+\/icons\/[0-9A-Za-z]+\.png$/.test(key)) throw new Error('Invalid icon key');
	return join(ICON_DIR, key);
}

export async function putIcon(key: string, png: Uint8Array) {
	const path = iconPath(key);

	if (s3) {
		await s3.send(
			new PutObjectCommand({
				Bucket: R2_BUCKET_NAME,
				Key: key,
				Body: png,
				ContentType: 'image/png',
				CacheControl: 'public, max-age=86400'
			})
		);
		return;
	}

	await mkdir(dirname(path), { recursive: true });
	// Write next to the target first, so nobody can read half an icon.
	const temporary = `${path}.${randomUUID()}.tmp`;
	await writeFile(temporary, png);
	await rename(temporary, path);
}

/** The PNG, or null when there is no such icon. */
export async function getIcon(key: string): Promise<Uint8Array<ArrayBuffer> | null> {
	const path = iconPath(key);

	try {
		if (s3) {
			const object = await s3.send(new GetObjectCommand({ Bucket: R2_BUCKET_NAME, Key: key }));
			return new Uint8Array(await object.Body!.transformToByteArray());
		}
		return new Uint8Array(await readFile(path));
	} catch (err) {
		const { code, name } = err as { code?: string; name?: string };
		if (code === 'ENOENT' || name === 'NoSuchKey') return null;
		throw err;
	}
}

export function iconResponse(png: Uint8Array<ArrayBuffer>) {
	return new Response(png, {
		headers: {
			'Content-Type': 'image/png',
			'Cache-Control': 'public, max-age=86400',
			'X-Content-Type-Options': 'nosniff'
		}
	});
}
