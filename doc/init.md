Sample init scripts and service configuration for kristatechd
==========================================================

Sample scripts and configuration files for systemd, Upstart and OpenRC
can be found in the contrib/init folder.

    contrib/init/kristatechd.service:    systemd service unit configuration
    contrib/init/kristatechd.openrc:     OpenRC compatible SysV style init script
    contrib/init/kristatechd.openrcconf: OpenRC conf.d file
    contrib/init/kristatechd.conf:       Upstart service configuration file
    contrib/init/kristatechd.init:       CentOS compatible SysV style init script
    contrib/init/org.kristatech.kristatechd.plist: macOS launchd agent configuration

Service User
---------------------------------

All three Linux startup configurations assume the existence of a "kristatech" user
and group.  They must be created before attempting to use these scripts.
The macOS configuration assumes kristatechd will be set up for the current user.

Configuration
---------------------------------

When running `kristatechd` with the `-server` flag (set by default) and no `rpcpassword` set, it automatically generates a `.cookie` file with random credentials on startup (deleted cleanly on shutdown), allowing local RPC clients to authenticate without editing `kristatech.conf` manually. You may optionally set `rpcuser` and a strong `rpcpassword` in `kristatech.conf` (or via flags) for fixed RPC authentication.

> **Caveat (OpenRC & Upstart):** Although `kristatechd` supports cookie authentication without `rpcpassword`, `contrib/init/kristatechd.openrc` (`checkconfig()`) and `contrib/init/kristatechd.conf` (`pre-start script`) explicitly check for a `^rpcpassword=` line in `kristatech.conf` and refuse to start if it is missing. Configure `rpcpassword` when using those init scripts, or remove that check locally if you intend to rely on `.cookie` authentication.

By default the cookie is stored in the data directory, and its location can be overridden with `-rpccookiefile`.

`conf` and `pid` accept relative paths which are interpreted as relative to the data directory. `-wallet=<name>` may be specified multiple times in `kristatechd` and accepts a wallet name or relative subdirectory path using `/` separators (max 128 chars; no leading/trailing `/`, and no `.`, `..`, `database`, or `backups` path components), resolved inside `-walletdir=<dir>` (defaults to the data directory; symlinks rejected).

For an example configuration file that describes the configuration settings,
see contrib/debian/examples/kristatech.conf.

Paths
---------------------------------

### Linux

All three configurations assume several paths that might need to be adjusted.

Binary:              /usr/bin/kristatechd
Configuration file:  /etc/kristatech/kristatech.conf
Data directory:      /var/lib/kristatechd
PID file:            `/var/run/kristatechd/kristatechd.pid` (OpenRC and Upstart) or `/run/kristatechd/kristatechd.pid` (systemd)
Lock file:           `/var/lock/subsys/kristatechd` (CentOS)

The configuration file, PID directory (if applicable) and data directory
should all be owned by the kristatech user and group.  It is advised for security
reasons to make the configuration file and data directory only readable by the
kristatech user and group.  Access to kristatech-cli and other kristatechd rpc clients
can then be controlled by group membership.

NOTE: When using the systemd .service file, the creation of the aforementioned
directories and the setting of their permissions is automatically handled by
systemd. Directories are given a permission of 710, giving the kristatech group
access to files under it _if_ the files themselves give permission to the
kristatech group to do so (e.g. when `-sysperms` is specified). This does not allow
for the listing of files under the directory.

NOTE: It is not currently possible to override `datadir` in
`/etc/kristatech/kristatech.conf` with the current systemd, OpenRC, and Upstart init
files out-of-the-box. This is because the command line options specified in the
init files take precedence over the configurations in
`/etc/kristatech/kristatech.conf`. However, some init systems have their own
configuration mechanisms that would allow for overriding the command line
options specified in the init files (e.g. setting `BITCOIND_DATADIR` for
OpenRC).

### macOS

Binary:              `/usr/local/bin/kristatechd`
Configuration file:  `~/Library/Application Support/KristaTech/kristatech.conf`
Data directory:      `~/Library/Application Support/KristaTech`
Lock file:           `~/Library/Application Support/KristaTech/.lock`

Installing Service Configuration
-----------------------------------

### systemd

Installing this .service file consists of just copying it to
/usr/lib/systemd/system directory, followed by the command
`systemctl daemon-reload` in order to update running systemd configuration.

To test, run `systemctl start kristatechd` and to enable for system startup run
`systemctl enable kristatechd`

NOTE: When installing for systemd in Debian/Ubuntu the .service file needs to be copied to the /lib/systemd/system directory instead.

### OpenRC

Rename kristatechd.openrc to kristatechd and drop it in /etc/init.d.  Double
check ownership and permissions and make it executable.  Test it with
`/etc/init.d/kristatechd start` and configure it to run on startup with
`rc-update add kristatechd`

### Upstart (for Debian/Ubuntu based distributions)

Upstart is the default init system for Debian/Ubuntu versions older than 15.04. If you are using version 15.04 or newer and haven't manually configured upstart you should follow the systemd instructions instead.

Drop kristatechd.conf in /etc/init.  Test by running `service kristatechd start`
it will automatically start on reboot.

NOTE: This script is incompatible with CentOS 5 and Amazon Linux 2014 as they
use old versions of Upstart and do not supply the start-stop-daemon utility.

### CentOS

Copy kristatechd.init to /etc/init.d/kristatechd. Test by running `service kristatechd start`.

Using `contrib/init/kristatechd.init`, you can adjust the binary path, lockfile, and `kristatechd` flags by setting the `BITCOIND_BIN`, `BITCOIND_LOCKFILE`, and `BITCOIND_OPTS` environment variables in `/etc/sysconfig/kristatechd` (note: `DAEMONOPTS` is forwarded to the SysV `daemon` wrapper function itself rather than to `kristatechd`).

### macOS

Copy org.kristatech.kristatechd.plist into ~/Library/LaunchAgents. Load the launch agent by
running `launchctl load ~/Library/LaunchAgents/org.kristatech.kristatechd.plist`.

This Launch Agent will cause kristatechd to start whenever the user logs in.

NOTE: This approach is intended for those wanting to run kristatechd as the current user.
You will need to modify org.kristatech.kristatechd.plist if you intend to use it as a
Launch Daemon with a dedicated kristatech user.

Auto-respawn
-----------------------------------

Auto respawning is currently only configured for Upstart and systemd.
Reasonable defaults have been chosen but YMMV.
