import { customType } from 'drizzle-orm/sqlite-core';
import { encryptionPurpose, EncryptionUtil } from '../utils/EncryptionUtil';

let encryption: EncryptionUtil | undefined;

/** Reads APP_KEY on first use, because the admin panel loads the schema without having the key. */
export function getEncryption(): EncryptionUtil {
	return (encryption ??= new EncryptionUtil());
}

export function encryptedJson<T>(table: string) {
	return (column: string) => {
		const purpose = encryptionPurpose(table, column);

		return customType<{ data: T; driverData: Buffer }>({
			dataType() {
				return 'blob';
			},
			toDriver(value: T): Buffer {
				return getEncryption().encryptJson(value, purpose);
			},
			fromDriver(value: Buffer): T {
				return getEncryption().decryptJson<T>(value, purpose);
			}
		})(column);
	};
}

export function encryptedString(table: string) {
	return (column: string) => {
		const purpose = encryptionPurpose(table, column);

		return customType<{ data: string; driverData: Buffer }>({
			dataType() {
				return 'blob';
			},
			toDriver(value: string): Buffer {
				return getEncryption().encryptString(value, purpose);
			},
			fromDriver(value: Buffer): string {
				return getEncryption().decryptString(value, purpose);
			}
		})(column);
	};
}
