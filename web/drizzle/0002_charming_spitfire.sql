CREATE TABLE `presence_session` (
	`id` text PRIMARY KEY NOT NULL,
	`discord_account_id` text NOT NULL,
	`title_id` text,
	`activity` text,
	`discord_token` text,
	`published_at` integer,
	`started_at` integer NOT NULL,
	`last_synced_at` integer,
	FOREIGN KEY (`discord_account_id`) REFERENCES `discord_account`(`id`) ON UPDATE no action ON DELETE no action
);
--> statement-breakpoint
CREATE UNIQUE INDEX `presence_session_discord_account_id_unique` ON `presence_session` (`discord_account_id`);