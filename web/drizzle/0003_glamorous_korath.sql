CREATE TABLE `wii_u_title` (
	`title_id` text PRIMARY KEY NOT NULL,
	`status` text NOT NULL,
	`icon_key` text,
	`region_flags` integer,
	`fetched_at` integer NOT NULL
);
--> statement-breakpoint
CREATE TABLE `wii_u_title_texts` (
	`title_id` text NOT NULL,
	`language` integer NOT NULL,
	`short_name` text NOT NULL,
	`long_name` text NOT NULL,
	`publisher` text NOT NULL,
	PRIMARY KEY(`title_id`, `language`),
	FOREIGN KEY (`title_id`) REFERENCES `wii_u_title`(`title_id`) ON UPDATE no action ON DELETE cascade
);
