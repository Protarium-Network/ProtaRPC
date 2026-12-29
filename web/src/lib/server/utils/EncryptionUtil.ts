import 'dotenv/config';
import { createCipheriv, createDecipheriv, hkdfSync, randomBytes } from 'node:crypto';

export const EncryptionInfoSymbol = Symbol('EncryptionInfo');

export interface EncryptionInfo {
	/** true when the value was encrypted with a non-current key and should be re-encrypted. */
	needs_update: boolean;
	keyId: string;
}

export type Decrypted = Buffer & { [EncryptionInfoSymbol]: EncryptionInfo };

const KEY_LENGTH = 32;
const KEY_ID_LENGTH = 4;
const IV_LENGTH = 12;
const TAG_LENGTH = 16;

const HKDF_NAMESPACE = 'protarpc/v1/';

interface KeyEntry {
	id: Buffer;
	idHex: string;
	key: Buffer;
	current: boolean;
}

export function encryptionPurpose(table: string, column: string): string {
	return `${table}.${column}`;
}

export class EncryptionUtil {
	private readonly current: KeyEntry;
	private readonly byId: Map<string, KeyEntry>;
	private readonly purposeKeys = new Map<string, Buffer>();

	constructor(
		key_encrypt = Buffer.from(process.env.APP_KEY ?? '', 'base64url'),
		key_decrypt = (process.env.APP_KEY_PREVIOUS ?? '')
			.split(/,|\n/)
			.map((line) => line.replace(/#.*$/, '').trim())
			.filter(Boolean)
			.map((k) => Buffer.from(k, 'base64url'))
	) {
		if (key_encrypt.length !== KEY_LENGTH) {
			throw new Error('Invalid encryption key length');
		}

		this.current = this.deriveEntry(key_encrypt, true);
		this.byId = new Map([[this.current.idHex, this.current]]);

		key_decrypt.forEach((key, index) => {
			if (key.length !== KEY_LENGTH) {
				throw new Error('Invalid decryption key (#' + index + ') length');
			}

			const entry = this.deriveEntry(key, false);
			const existing = this.byId.get(entry.idHex);

			if (existing) {
				if (!existing.key.equals(key)) {
					throw new Error('Encryption key id collision');
				}

				return;
			}

			this.byId.set(entry.idHex, entry);
		});
	}

	get currentKeyId(): string {
		return this.current.idHex;
	}

	/**
	 * encrypts bytes into the layout
	 * [key id (4)] [iv (12)] [ciphertext] [auth tag (16)]
	 *
	 * `purpose` is authenticated, so a blob only decrypts back for the exact
	 * table/column it was written for.
	 */
	encrypt(data: Uint8Array, purpose: string): Buffer {
		const entry = this.current;
		const iv = randomBytes(IV_LENGTH);

		const cipher = createCipheriv('aes-256-gcm', this.purposeKey(purpose, entry), iv, {
			authTagLength: TAG_LENGTH
		});
		cipher.setAAD(this.aad(purpose, entry));

		return Buffer.concat([entry.id, iv, cipher.update(data), cipher.final(), cipher.getAuthTag()]);
	}

	encryptString(data: string, purpose: string): Buffer {
		return this.encrypt(Buffer.from(data, 'utf-8'), purpose);
	}

	encryptJson<T>(data: T, purpose: string): Buffer {
		return this.encryptString(JSON.stringify(data), purpose);
	}

	decrypt(data: Uint8Array, purpose: string): Decrypted {
		if (data.length < KEY_ID_LENGTH + IV_LENGTH + TAG_LENGTH) {
			throw new Error('Invalid encrypted data (malformed)');
		}

		const buf = Buffer.from(data);
		const entry = this.byId.get(buf.subarray(0, KEY_ID_LENGTH).toString('hex'));

		if (!entry) {
			throw new Error('Invalid encrypted data (unknown key id)');
		}

		const decipher = createDecipheriv(
			'aes-256-gcm',
			this.purposeKey(purpose, entry),
			buf.subarray(KEY_ID_LENGTH, KEY_ID_LENGTH + IV_LENGTH),
			{ authTagLength: TAG_LENGTH }
		);
		decipher.setAAD(this.aad(purpose, entry));
		decipher.setAuthTag(buf.subarray(buf.length - TAG_LENGTH));

		const result = Buffer.concat([
			decipher.update(buf.subarray(KEY_ID_LENGTH + IV_LENGTH, buf.length - TAG_LENGTH)),
			decipher.final()
		]);

		return Object.assign(result, {
			[EncryptionInfoSymbol]: {
				needs_update: !entry.current,
				keyId: entry.idHex
			} satisfies EncryptionInfo
		});
	}

	decryptString(data: Uint8Array, purpose: string): string {
		return this.decrypt(data, purpose).toString('utf-8');
	}

	decryptJson<T>(data: Uint8Array, purpose: string): T {
		return JSON.parse(this.decryptString(data, purpose)) as T;
	}

	private deriveEntry(key: Buffer, current: boolean): KeyEntry {
		const id = Buffer.from(
			hkdfSync('sha256', key, '', HKDF_NAMESPACE + 'key-id', KEY_LENGTH)
		).subarray(0, KEY_ID_LENGTH);

		return { id, idHex: id.toString('hex'), key, current };
	}

	private purposeKey(purpose: string, entry: KeyEntry): Buffer {
		if (!purpose) {
			throw new Error('Encryption purpose is required');
		}

		const cacheKey = `${entry.idHex}:${purpose}`;
		let key = this.purposeKeys.get(cacheKey);

		if (!key) {
			key = Buffer.from(hkdfSync('sha256', entry.key, '', HKDF_NAMESPACE + purpose, KEY_LENGTH));
			this.purposeKeys.set(cacheKey, key);
		}

		return key;
	}

	private aad(purpose: string, entry: KeyEntry): Buffer {
		return Buffer.concat([entry.id, Buffer.from(purpose, 'utf-8')]);
	}
}
