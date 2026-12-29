ALTER TABLE `discord_account` RENAME COLUMN "linked_at" TO "created_at";--> statement-breakpoint
CREATE TABLE `auth_session` (
	`id` text PRIMARY KEY NOT NULL,
	`discord_account_id` text NOT NULL,
	`created_at` integer NOT NULL,
	`expires_at` integer NOT NULL,
	FOREIGN KEY (`discord_account_id`) REFERENCES `discord_account`(`id`) ON UPDATE no action ON DELETE cascade
);
--> statement-breakpoint
CREATE INDEX `session_discord_account_idx` ON `auth_session` (`discord_account_id`);--> statement-breakpoint
CREATE TABLE `link_request` (
	`id` text PRIMARY KEY NOT NULL,
	`code` text NOT NULL,
	`secret_hash` text NOT NULL,
	`discord_account_id` text,
	`expires_at` integer NOT NULL,
	FOREIGN KEY (`discord_account_id`) REFERENCES `discord_account`(`id`) ON UPDATE no action ON DELETE cascade
);
--> statement-breakpoint
CREATE UNIQUE INDEX `link_request_code_unique` ON `link_request` (`code`);--> statement-breakpoint
CREATE UNIQUE INDEX `link_request_secret_hash_unique` ON `link_request` (`secret_hash`);--> statement-breakpoint
CREATE TABLE `wii_u` (
	`id` text PRIMARY KEY NOT NULL,
	`discord_account_id` text NOT NULL,
	`token_hash` text NOT NULL,
	`created_at` integer NOT NULL,
	`last_seen_at` integer,
	`revoked_at` integer,
	FOREIGN KEY (`discord_account_id`) REFERENCES `discord_account`(`id`) ON UPDATE no action ON DELETE cascade
);
--> statement-breakpoint
CREATE UNIQUE INDEX `wii_u_token_hash_unique` ON `wii_u` (`token_hash`);