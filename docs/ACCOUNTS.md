# Official accounts and profile kit

Status on 2026-12-16. This file records public account information only. Passwords,
authenticator secrets, and backup codes are **not** stored in this repository.

## Created accounts

| Service | Identity | Status | 2FA |
| --- | --- | --- | --- |
| Email | `revocoin.rvc@gmail.com` | Created and signed in. Display name `RevoCoin RVC`; birth date 1990-01-01; gender rather not say. Recovery email and phone not added yet. | Google account protections left at defaults; recovery setup incomplete. |
| X | [`@RevoCoinRVC`](https://x.com/RevoCoinRVC) | Created, email verified, profile and artwork live. | Authenticator app enabled; backup code saved privately. |
| Reddit | [`u/RevoCoinRVC`](https://www.reddit.com/user/RevoCoinRVC/) | Created, email verified, profile and artwork live. | Authenticator app enabled; 10 backup codes saved privately. |
| Bitcoin Talk | `RevoCoinRVC` (planned) | Registration form filled, including username, email, and password. **Waiting for a person to solve the visual CAPTCHA and reCAPTCHA and submit it.** No account exists yet. | Not available until registration completes. |

Handles were chosen to match across platforms. Never buy followers, engagement,
volume, or promotion; never mass-DM; never ask for a seed phrase or private key.
Do not run signup or posting bots.

## Live profiles

### X

- **Handle:** `@RevoCoinRVC`
- **Display name:** `RevoCoin (RVC)`
- **Location:** `Independent`
- **Website:** `https://coolblox.github.io/RevoCoin/`
- **Bio (153 characters):**

  ```text
  Independent proof-of-work currency. Fair launch: no premine, no founder allocation, no token sale. Experimental, unaudited, no listing or reliable price.
  ```

- **Artwork:** `site/social/avatar-400.png` uploaded as avatar;
  `site/social/banner-1500x500.png` uploaded as header. Both were checked live
  on the public profile.
- **2FA:** authenticator app enabled and verified. The backup code is kept only
  in the private credential file.

### Reddit

- **Username:** `u/RevoCoinRVC`
- **Display name:** `RevoCoin (RVC)`
- **About (200 characters, the profile maximum):**

  ```text
  Maintainer account for RevoCoin (RVC), independent SHA-256d PoW currency. No premine, no founder allocation, no token sale. Experimental, unaudited, no listing or reliable price. Relay may be offline.
  ```

- **Artwork:** the RevoCoin avatar and banner were rendered into Reddit's upload
  inputs. Reddit serves the profile avatar at 256x256 and crops the banner to
  1280x384; both were checked visually after saving.
- **2FA:** authenticator app enabled and verified. Ten backup codes are kept
  only in the private credential file.

## Pending steps

### Reddit community

`r/RevoCoin` does not exist: a Reddit community search returned no matching
subreddit, and opening the subreddit redirected to search results. Two creation
attempts from the brand-new `u/RevoCoinRVC` account were rejected with Reddit's
generic "please wait a few seconds and try again" and "That was a tricky one"
messages. Do not retry in a loop or try to work around the limit. Wait for the
account to age, then try `r/RevoCoin` again with the copy below; use
`r/RevoCoinRVC` only if the first choice is taken.

**Proposed title:** `RevoCoin (RVC) — independent proof-of-work currency`

**Proposed description:**

```text
Official updates for RevoCoin (RVC): an independent SHA-256d proof-of-work currency with its own genesis, addresses, ports, and files. Fair launch: no premine, no founder allocation, no token sale. Experimental, unaudited, no exchange listing, no reliable price. Maintainer-run: u/RevoCoinRVC. Relay and explorer may be offline.
```

Use the community only for release notes, network updates, and technical
questions from `docs/ANNOUNCE.md`, never for price talk.

### Bitcoin Talk

The registration page at `https://bitcointalk.org/index.php?action=register` is
filled with:

- **Username:** `RevoCoinRVC`
- **Email:** `revocoin.rvc@gmail.com`
- **Hide email address from public:** checked
- **Password / Verify password:** filled from the private credential file

A person must type the letters from the visual verification image, complete the
reCAPTCHA, and click **Register**. If the forum asks for email confirmation after
signup, open the message sent to `revocoin.rvc@gmail.com`. Once registered:

- **Avatar:** `site/social/avatar-400.png`
- **Personal text:** `Maintainer of RevoCoin (RVC)`
- **Website:** `https://coolblox.github.io/RevoCoin/`
- **Signature (if unlocked):**
  `RevoCoin (RVC): independent SHA-256d PoW, no premine. Experimental, unaudited, no listing, no reliable price.`
- **First post:** the Bitcoin Talk draft in `docs/ANNOUNCE.md`, as a new topic
  in **Announcements (Altcoins)**. Refresh height and supply from
  `https://desktop-b5l3vi2.tail1fad98.ts.net/status` immediately before posting.

New Bitcoin Talk accounts are often restricted at first. Follow the forum's
prompts and rules; do not pad posts to raise activity.

## Profile assets

Rendered from the existing RevoCoin logo; no stock artwork.

| File | Size | Use |
| --- | --- | --- |
| `site/social/avatar-400.png` | 400x400 | X avatar, Reddit avatar, Bitcoin Talk avatar |
| `site/social/banner-1500x500.png` | 1500x500 | X header, Reddit profile banner |

## Launch posts

Use `docs/ANNOUNCE.md` for the canonical facts block and drafts. Before every
post, refresh the live values:

```powershell
Invoke-RestMethod https://desktop-b5l3vi2.tail1fad98.ts.net/status
```

Use `height` for the block height and divide `unspent` by `100000000` for the
supply in RVC. A snapshot from launch day is height 311, supply 15,550 RVC.

Posting order once Bitcoin Talk registration is complete:

1. **Bitcoin Talk thread** in Announcements (Altcoins).
2. **X thread** from `@RevoCoinRVC` using the six-post draft in
   `docs/ANNOUNCE.md`.
3. **Reddit post** only where rules allow it, starting with the project
   community once subreddit creation succeeds. Do not cross-post the same text
   to many communities on the same day.

Every post must disclose that the poster is the maintainer and include the
status line: no exchange listing, no reliable price, unaudited software,
intentionally easy proof-of-work, experimental currency and not an investment.

## Credentials and security

- Account passwords, X and Reddit authenticator secrets, and backup codes were
  moved into a Windows DPAPI-encrypted bundle under the user's `Documents`
  folder, outside the repository. A helper script there opens it in Notepad for
  the signed-in Windows user. Plaintext temporary copies were deleted.
- The bundle can only be decrypted by the same Windows user on this PC. Move
  the secrets into a password manager and keep offline recovery codes so a
  Windows profile loss does not lock the accounts out.
- The project email is the single point of failure. Add a recovery email or
  phone and save the account passwords offline. Never commit credentials.
- Never post wallet seed phrases, private keys, or wallet files anywhere.

## Status checklist

- [x] Project email `revocoin.rvc@gmail.com` created
- [x] X `@RevoCoinRVC` created, email verified, 2FA on, profile complete
- [x] Reddit `u/RevoCoinRVC` created, email verified, 2FA on, profile complete
- [ ] Bitcoin Talk `RevoCoinRVC`: human CAPTCHA step, then profile and first thread
- [ ] Reddit community `r/RevoCoin` created after the account is old enough
- [ ] X launch thread posted with refreshed height and supply
- [ ] Reddit launch post in a venue that allows it
- [ ] Move secrets into the user's password manager and store recovery codes offline
- [x] Credentials encrypted with Windows DPAPI outside the repo; plaintext temp copies removed
