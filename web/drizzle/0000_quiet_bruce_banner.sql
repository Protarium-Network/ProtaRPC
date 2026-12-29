CREATE TABLE `discord_account` (
	`id` text PRIMARY KEY NOT NULL,
	`discord_user_id` text NOT NULL,
	`discord_username` text NOT NULL,
	`discord_avatar` text,
	`discord_auth` blob NOT NULL,
	`linked_at` integer NOT NULL
);
--> statement-breakpoint
CREATE UNIQUE INDEX `discord_account_discord_user_id_unique` ON `discord_account` (`discord_user_id`);