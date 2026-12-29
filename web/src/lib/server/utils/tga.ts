/** Decodes the TGA files the Wii U uses for icons: 24 or 32 bits per pixel, optionally compressed. */
export function decodeTga(tga: Uint8Array): { width: number; height: number; rgba: Buffer } {
	if (tga.byteLength < 18) throw new Error('TGA is too short');

	const header = new DataView(tga.buffer, tga.byteOffset, tga.byteLength);
	const type = tga[2];
	const width = header.getUint16(12, true);
	const height = header.getUint16(14, true);
	const bytesPerPixel = tga[16] / 8;
	const rightToLeft = (tga[17] & 0x10) !== 0;
	const topToBottom = (tga[17] & 0x20) !== 0;

	if (tga[1] !== 0 || (type !== 2 && type !== 10)) throw new Error('Unsupported TGA type');
	if (bytesPerPixel !== 3 && bytesPerPixel !== 4) throw new Error('Unsupported TGA depth');
	if (!width || !height || width > 1024 || height > 1024) throw new Error('Unsupported TGA size');

	const total = width * height;
	const rgba = Buffer.alloc(total * 4);
	let input = 18 + tga[0];
	let pixel = 0;

	const need = (bytes: number) => {
		if (input + bytes > tga.byteLength) throw new Error('TGA is cut off');
	};
	const writePixel = (from: number) => {
		const column = pixel % width;
		const row = Math.floor(pixel / width);
		const x = rightToLeft ? width - 1 - column : column;
		const y = topToBottom ? row : height - 1 - row;
		const to = (y * width + x) * 4;
		rgba[to] = tga[from + 2];
		rgba[to + 1] = tga[from + 1];
		rgba[to + 2] = tga[from];
		rgba[to + 3] = bytesPerPixel === 4 ? tga[from + 3] : 255;
		pixel++;
	};

	while (pixel < total) {
		let count = total;
		let repeat = false;
		if (type === 10) {
			need(1);
			const packet = tga[input++];
			count = (packet & 0x7f) + 1;
			repeat = (packet & 0x80) !== 0;
			if (pixel + count > total) throw new Error('TGA has too many pixels');
		}

		need(repeat ? bytesPerPixel : count * bytesPerPixel);
		for (let i = 0; i < count; i++) {
			writePixel(input);
			if (!repeat) input += bytesPerPixel;
		}
		if (repeat) input += bytesPerPixel;
	}

	return { width, height, rgba };
}
