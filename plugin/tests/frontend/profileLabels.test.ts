import { describe, expect, test } from "vitest";
import { profileListLabels } from "../../src/config/profileLabels";

// Mirrors engine/mako-common/tests/profile_metadata_tests.cpp so the Decky
// menu and the Qt list tell clashing names apart the same way.
describe("profileListLabels", () => {
  const displayNames: Record<string, string> = {
    mako: "Default",
    "game-1": "Dolphin",
    "game-2": "Dolphin",
    "game-3": "Video",
    "game-4": "Default",
    Solo: "Solo Game",
  };
  const labelFor = (profileName: string) =>
    displayNames[profileName] ?? profileName;

  test("adds the profile name only to clashing labels that differ from it", () => {
    expect(
      profileListLabels(
        ["mako", "game-1", "game-2", "Video", "game-3", "game-4", "Solo"],
        labelFor,
      ),
    ).toEqual([
      "Default",
      "Dolphin (game-1)",
      "Dolphin (game-2)",
      "Video",
      "Video (game-3)",
      "Default (game-4)",
      "Solo Game",
    ]);
  });

  test("leaves unique labels unchanged", () => {
    expect(profileListLabels(["mako", "Solo"], labelFor)).toEqual([
      "Default",
      "Solo Game",
    ]);
  });
});
