CREATE TABLE IF NOT EXISTS `account_item_attune` (
    `account_id` INT UNSIGNED NOT NULL,
    `item_entry` INT UNSIGNED NOT NULL,
    `random_prop_id` INT NOT NULL DEFAULT 0,
    `xp` DOUBLE NOT NULL DEFAULT 0,
    `xp_required` DOUBLE NOT NULL DEFAULT 100,
    `attuned` TINYINT UNSIGNED NOT NULL DEFAULT 0,
    `updated_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (`account_id`, `item_entry`, `random_prop_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS `character_attune_repeatable` (
    `guid` INT UNSIGNED NOT NULL,
    `quest_id` INT UNSIGNED NOT NULL,
    PRIMARY KEY (`guid`, `quest_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS `character_attune_rate` (
    `guid` INT UNSIGNED NOT NULL,
    `xp_rate` FLOAT NOT NULL DEFAULT 1.0,
    PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;
