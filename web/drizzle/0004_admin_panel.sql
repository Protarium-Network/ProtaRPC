CREATE TABLE `homebrew_title` (
	`key` text PRIMARY KEY NOT NULL,
	`match_name` text NOT NULL,
	`display_name` text NOT NULL,
	`publisher` text,
	`icon_hash` text,
	`updated_at` integer NOT NULL
);
--> statement-breakpoint
ALTER TABLE `wii_u_title` ADD `is_custom` integer DEFAULT false NOT NULL;