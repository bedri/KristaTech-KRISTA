Unauthenticated REST Interface
==============================

The REST API can be enabled with the `-rest` option.

Supported API
-------------

#### Transactions
`GET /rest/tx/<TX-HASH>.<bin|hex|json>`

Given a transaction hash: returns a transaction in binary, hex-encoded binary, or JSON formats.

For full TX query capability, one must enable the transaction index via "txindex=1" command line / configuration option. (enabled by default)

#### Blocks
`GET /rest/block/<BLOCK-HASH>.<bin|hex|json>`
`GET /rest/block/notxdetails/<BLOCK-HASH>.<bin|hex|json>`

Given a block hash: returns a block, in binary, hex-encoded binary or JSON formats.

The HTTP request and response are both handled entirely in-memory, thus making maximum memory usage at least ~18 MB (8 MB max block via `MAX_BLOCK_SIZE_CURRENT`, plus hex encoding and JSON/HTTP overhead) per request.

With the /notxdetails/ option JSON response will only contain the transaction hash instead of the complete transaction details. The option only affects the JSON response.

#### Blockheaders
`GET /rest/headers/<COUNT>/<BLOCK-HASH>.<bin|hex|json>`

Given a block hash: returns <COUNT> amount of blockheaders in upward direction.

#### Chaininfos
`GET /rest/chaininfo.json`

Returns various state info regarding block chain processing.
Only supports JSON as output format.
* chain : (string) current network name as defined in BIP70 (main, test, regtest)
* blocks : (numeric) the current number of blocks processed in the server
* headers : (numeric) the current number of headers we have validated
* bestblockhash : (string) the hash of the currently best block
* difficulty : (numeric) the current difficulty
* verificationprogress : (numeric) estimate of verification progress [0..1]
* chainwork : (string) total amount of work in active chain, in hexadecimal
* size_on_disk : (numeric) the estimated size of the block and undo files on disk
* pruned : (boolean) if the blocks are subject to pruning
* pruneheight : (numeric) lowest-height complete block stored (only present if `pruned` is true)
* automatic_pruning : (boolean) whether automatic pruning is enabled (only present if `pruned` is true)
* prune_target_size : (numeric) the target size in bytes used by pruning (only present if `automatic_pruning` is true)
* snapshot_base_height : (numeric) base height of a loaded AssumeUTXO snapshot (only present when a snapshot is loaded)
* snapshot_base_hash : (string) base block hash of a loaded AssumeUTXO snapshot (only present when a snapshot is loaded)
* upgrades : (object) status of network upgrades and height-gated activations (`activationheight`, `status`, `info`)

#### Query UTXO set
`GET /rest/getutxos/<checkmempool>/<txid>-<n>/<txid>-<n>/.../<txid>-<n>.<bin|hex|json>`

The getutxo command allows querying of the UTXO set given a set of outpoints.
See BIP64 for input and output serialisation:
https://github.com/bitcoin/bips/blob/master/bip-0064.mediawiki

Example:
```
$ curl localhost:27979/rest/getutxos/checkmempool/b2cdfd7b89def827ff8af7cd9bff7627ff72e5e8b0f71210f92ea7a4000c5d75-0.json 2>/dev/null | json_pp
{
   "chaintipHash" : "00000000fb01a7f3745a717f8caebee056c484e6e0bfe4a9591c235bb70506fb",
   "chainHeight" : 325347,
   "utxos" : [
      {
         "scriptPubKey" : {
            "addresses" : [
               "KTexampleAddress1234567890abcdefg"
            ],
            "type" : "pubkeyhash",
            "hex" : "76a9141c7cebb529b86a04c683dfa87be49de35bcf589e88ac",
            "reqSigs" : 1,
            "asm" : "OP_DUP OP_HASH160 1c7cebb529b86a04c683dfa87be49de35bcf589e OP_EQUALVERIFY OP_CHECKSIG"
         },
         "value" : 8.8687,
         "height" : 2147483647
      }
   ],
   "bitmap" : "1"
}
```

#### Memory pool
`GET /rest/mempool/info.json`

Returns various information about the TX mempool.
Only supports JSON as output format.
* size : (numeric) the number of transactions in the TX mempool
* bytes : (numeric) size of the TX mempool in bytes
* usage : (numeric) total dynamic memory usage for the mempool in bytes

`GET /rest/mempool/contents.json`

Returns transactions in the TX mempool.
Only supports JSON as output format. Capped at `MAX_REST_MEMPOOL_TXS = 5000` entries; larger mempools return `400 Bad Request` directing callers to RPC `getrawmempool`.

Risks
-------------
`kristatechd` enforces HTTP `Host` header allowlist validation (`IsAllowedHTTPRequestHost()` in `src/httpserver.cpp`), returning `403 Forbidden` for untrusted `Host` headers outside `localhost`, numeric IPv4/IPv6 literals, or explicitly configured `-rpcbind` hostnames to defend against browser DNS-rebinding attacks. However, direct localhost access still presents risks: running a web browser on the same node with a REST-enabled `kristatechd` allows prepared XSS websites to read tx/block data by placing links like `<script src="http://127.0.0.1:27979/rest/tx/1234567890.json">`, which might break the node's privacy.
