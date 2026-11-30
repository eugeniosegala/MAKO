import { useEffect, useMemo, useRef, useState } from "react";
import type { AppOverview, DropdownOption } from "@decky/ui";
import {
  captureGameProfile,
  createProfile,
  deleteProfile,
  getProfiles,
  type ProfileDetails,
  type ProfilesResult,
  renameProfile,
  resetProfileConfig,
} from "../api/makoApi";
import { DEFAULT_PROFILE_NAME } from "../config/configSchema";
import { profileListLabels } from "../config/profileLabels";
import type { ProfilesSnapshot } from "./panelSnapshot";
import { showErrorToast, showSuccessToast } from "../utils/toastUtils";
import t from "../i18n/i18n";

interface ProfileEditorModelOptions {
  editingProfile?: string;
  onBeforeProfileMutation?: () => Promise<void>;
  onProfileChange?: (profileName: string) => void | Promise<void>;
  // Reloads the editor after a profile's settings were reset in place.
  onProfileReset?: (profileName: string) => Promise<void>;
  mainRunningApp?: AppOverview;
  profileRevision?: number;
  // The list the panel last showed, until the first load replaces it.
  restoredProfiles?: ProfilesSnapshot | null;
  // null drops a restored list whose first live read failed.
  onProfilesLoaded?: (profiles: ProfilesSnapshot | null) => void;
}

/**
 * Owns the editable profile list and its backend transactions.
 *
 * This is deliberately separate from runtime profile synchronisation: the
 * offline dropdown selects a profile to edit and use for the next native stream;
 * local games retain automatic matching. A running game is captured explicitly
 * and otherwise locks the editor to the profile selected by the runtime session.
 */
export function useProfileEditorModel({
  editingProfile,
  onBeforeProfileMutation,
  onProfileChange,
  onProfileReset,
  mainRunningApp,
  profileRevision,
  restoredProfiles,
  onProfilesLoaded,
}: ProfileEditorModelOptions) {
  const [profiles, setProfiles] = useState<string[]>(
    restoredProfiles?.profiles ?? [],
  );
  const [profileDetails, setProfileDetails] = useState<ProfileDetails[]>(
    restoredProfiles?.details ?? [],
  );
  const [selectedProfile, setSelectedProfile] = useState(
    editingProfile || DEFAULT_PROFILE_NAME,
  );
  const editingProfileRef = useRef(editingProfile || DEFAULT_PROFILE_NAME);
  const [isLoading, setIsLoading] = useState(false);
  const profilesVerifiedRef = useRef(false);

  const loadProfiles = async (preferredProfile?: string): Promise<string> => {
    try {
      const result: ProfilesResult = await getProfiles();
      if (!result.success || !result.profiles) {
        throw new Error(
          result.error || t("PROFILE_UNKNOWN_ERROR", "Unknown error"),
        );
      }
      profilesVerifiedRef.current = true;
      setProfiles(result.profiles);
      setProfileDetails(result.profile_details || []);
      onProfilesLoaded?.({
        profiles: result.profiles,
        details: result.profile_details || [],
      });
      const resolvedProfile = result.profiles.includes(
        editingProfileRef.current,
      )
        ? editingProfileRef.current
        : preferredProfile && result.profiles.includes(preferredProfile)
          ? preferredProfile
          : result.current_profile &&
              result.profiles.includes(result.current_profile)
            ? result.current_profile
            : result.profiles.includes(DEFAULT_PROFILE_NAME)
              ? DEFAULT_PROFILE_NAME
              : result.profiles[0];
      if (resolvedProfile) setSelectedProfile(resolvedProfile);
      return resolvedProfile || DEFAULT_PROFILE_NAME;
    } catch (error) {
      console.error("Error loading profiles:", error);
      // A restored list is not evidence: without a live one the panel shows
      // what it shows without a snapshot.
      if (!profilesVerifiedRef.current && restoredProfiles) {
        setProfiles([]);
        setProfileDetails([]);
        onProfilesLoaded?.(null);
      }
      showErrorToast(
        t("PROFILE_LOAD_FAILED", "Failed to load profiles"),
        String(error),
      );
      return DEFAULT_PROFILE_NAME;
    }
  };

  useEffect(() => {
    void loadProfiles(editingProfile || DEFAULT_PROFILE_NAME);
  }, [editingProfile, profileRevision]);

  useEffect(() => {
    if (editingProfile) {
      editingProfileRef.current = editingProfile;
      setSelectedProfile(editingProfile);
    }
  }, [editingProfile]);

  const selectedDetails = useMemo(
    () =>
      profileDetails.find(
        (profile) => profile.profile_name === selectedProfile,
      ),
    [profileDetails, selectedProfile],
  );
  const runningProfile = useMemo(
    () =>
      profileDetails.find(
        (profile) =>
          profile.steam_app_id &&
          profile.steam_app_id === String(mainRunningApp?.appid || ""),
      ),
    [profileDetails, mainRunningApp],
  );

  const notifyProfileChanged = async (profileName: string) => {
    await loadProfiles(profileName);
    await onProfileChange?.(profileName);
    editingProfileRef.current = profileName;
    setSelectedProfile(profileName);
  };

  const switchProfile = async (profileName: string) => {
    setIsLoading(true);
    try {
      if (!profiles.includes(profileName)) {
        throw new Error(`Profile '${profileName}' does not exist`);
      }
      await onProfileChange?.(profileName);
      editingProfileRef.current = profileName;
      setSelectedProfile(profileName);
    } catch (error) {
      showErrorToast(
        t("PROFILE_SWITCH_FAILED", "Failed to switch profile"),
        String(error),
      );
    } finally {
      setIsLoading(false);
    }
  };

  const saveRunningGame = async () => {
    if (!mainRunningApp) return;
    setIsLoading(true);
    try {
      await onBeforeProfileMutation?.();
      const result = await captureGameProfile(
        String(mainRunningApp.appid),
        mainRunningApp.display_name,
        selectedProfile,
      );
      if (!result.success || !result.profile_name) {
        throw new Error(result.error || "Unknown error");
      }
      showSuccessToast(
        t("PROFILE_GAME_SAVED", "Game profile saved"),
        result.profile?.processes?.length
          ? `${mainRunningApp.display_name}: ${result.profile.processes.join(", ")}`
          : mainRunningApp.display_name,
      );
      await notifyProfileChanged(result.profile_name);
    } catch (error) {
      showErrorToast(
        t("PROFILE_GAME_SAVE_FAILED", "Could not save game profile"),
        String(error),
      );
    } finally {
      setIsLoading(false);
    }
  };

  const createSelectedProfile = async (name: string) => {
    setIsLoading(true);
    try {
      await onBeforeProfileMutation?.();
      const result = await createProfile(name, selectedProfile);
      if (!result.success || !result.profile_name)
        throw new Error(result.error || "Could not create profile");
      await notifyProfileChanged(result.profile_name);
    } catch (error) {
      showErrorToast(
        t("PROFILE_CREATE_FAILED", "Could not create profile"),
        String(error),
      );
    } finally {
      setIsLoading(false);
    }
  };

  const renameSelectedProfile = async (newName: string) => {
    setIsLoading(true);
    try {
      await onBeforeProfileMutation?.();
      const result = await renameProfile(selectedProfile, newName);
      if (!result.success || !result.profile_name) {
        throw new Error(result.error || "Unknown error");
      }
      await notifyProfileChanged(result.profile_name);
      showSuccessToast(t("PROFILE_RENAMED", "Profile renamed"), newName);
    } catch (error) {
      showErrorToast(
        t("PROFILE_RENAME_FAILED", "Failed to rename profile"),
        String(error),
      );
    } finally {
      setIsLoading(false);
    }
  };

  const deleteSelectedProfile = async () => {
    setIsLoading(true);
    try {
      await onBeforeProfileMutation?.();
      const deletedName = selectedDetails?.display_name || selectedProfile;
      const result = await deleteProfile(selectedProfile);
      if (!result.success) throw new Error(result.error || "Unknown error");
      const nextProfile = result.current_profile || DEFAULT_PROFILE_NAME;
      await notifyProfileChanged(nextProfile);
      showSuccessToast(t("PROFILE_DELETED", "Profile deleted"), deletedName);
    } catch (error) {
      showErrorToast(
        t("PROFILE_DELETE_FAILED", "Failed to delete profile"),
        String(error),
      );
    } finally {
      setIsLoading(false);
    }
  };

  const resetSelectedProfile = async () => {
    const profileName = selectedProfile;
    const resetName = selectedDetails?.display_name || profileName;
    setIsLoading(true);
    try {
      await onBeforeProfileMutation?.();
      const result = await resetProfileConfig(profileName);
      if (!result.success) throw new Error(result.error || "Unknown error");
      await onProfileReset?.(profileName);
      showSuccessToast(
        t("PROFILE_RESET_DONE", "Profile reset to defaults"),
        resetName,
      );
    } catch (error) {
      showErrorToast(
        t("PROFILE_RESET_FAILED", "Could not reset profile"),
        String(error),
      );
    } finally {
      setIsLoading(false);
    }
  };

  const profileLabels = profileListLabels(profiles, (profileName) => {
    const detail = profileDetails.find(
      (item) => item.profile_name === profileName,
    );
    return (
      detail?.display_name ||
      (profileName === DEFAULT_PROFILE_NAME
        ? t("PROFILE_DEFAULT", "Default")
        : profileName)
    );
  });
  const profileOptions: DropdownOption[] = profiles.map(
    (profileName, index) => ({
      data: profileName,
      label: profileLabels[index],
    }),
  );

  return {
    selectedProfile,
    selectedDetails,
    runningProfile,
    profileOptions,
    isLoading,
    switchProfile,
    saveRunningGame,
    createSelectedProfile,
    renameSelectedProfile,
    resetSelectedProfile,
    deleteSelectedProfile,
  };
}
