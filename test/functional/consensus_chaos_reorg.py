#!/usr/bin/env python3
# Copyright (c) 2026 The KristaTech Core Developers
# Distributed under the MIT/X11 software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test 3-node Regtest partition, competing V12 forks, deep reorg convergence, and post-reorg mining."""

from test_framework.test_framework import KristaTechTestFramework
from test_framework.util import (
    assert_equal,
    connect_nodes,
    disconnect_nodes,
    sync_blocks,
    wait_until,
)


class ConsensusChaosReorgTest(KristaTechTestFramework):
    def set_test_params(self):
        self.num_nodes = 3
        self.setup_clean_chain = True
        self.extra_args = [['-whitelist=127.0.0.1']] * 3

    def run_test(self):
        # 1. Cross Regtest UPGRADE_POMBL (height 200) across all 3 nodes.
        self.log.info("Mining 205 initial blocks across 3 connected nodes")
        self.nodes[0].generate(205)
        sync_blocks(self.nodes, timeout=120)

        tip_205 = self.nodes[0].getbestblockhash()
        for idx, node in enumerate(self.nodes):
            assert_equal(node.getblockcount(), 205)
            assert_equal(node.getbestblockhash(), tip_205)
            assert_equal(node.getblockheader(tip_205)['version'], 12)
            self.log.info("Node %d synced at height 205 (version 12)", idx)

        # 2. Partition node2 cleanly from {node0, node1}.
        self.log.info("Partitioning node2 from node0 and node1")
        disconnect_nodes(self.nodes[2], 1)
        disconnect_nodes(self.nodes[1], 2)
        disconnect_nodes(self.nodes[2], 0)
        disconnect_nodes(self.nodes[0], 2)
        wait_until(lambda: len(self.nodes[2].getpeerinfo()) == 0, timeout=15)

        # 3. Mine competing V12 forks: +4 on node0/node1 (height 209) vs +7 on node2 (height 212).
        self.log.info("Mining +4 blocks on partition {node0, node1} and +7 blocks on partition {node2}")
        self.nodes[0].generate(4)
        sync_blocks([self.nodes[0], self.nodes[1]], timeout=60)
        self.nodes[2].generate(7)

        fork_a_tip = self.nodes[0].getbestblockhash()
        fork_b_tip = self.nodes[2].getbestblockhash()
        assert_equal(self.nodes[0].getblockcount(), 209)
        assert_equal(self.nodes[1].getblockcount(), 209)
        assert_equal(self.nodes[2].getblockcount(), 212)
        assert_equal(self.nodes[0].getblockheader(fork_a_tip)['version'], 12)
        assert_equal(self.nodes[2].getblockheader(fork_b_tip)['version'], 12)
        assert fork_a_tip != fork_b_tip, "Competing forks must diverge"

        # 4. Reconnect node2 to node1 and node0 and verify reorg convergence to Fork B (height 212).
        self.log.info("Reconnecting partitions and syncing toward winning fork B (height 212)")
        connect_nodes(self.nodes[2], 1)
        connect_nodes(self.nodes[2], 0)
        sync_blocks(self.nodes, timeout=120)

        for idx, node in enumerate(self.nodes):
            assert_equal(node.getblockcount(), 212)
            assert_equal(node.getbestblockhash(), fork_b_tip)
            assert_equal(node.getblockheader(fork_b_tip)['version'], 12)
            self.log.info("Node %d converged on fork B tip at height 212", idx)

        # 5. Mine +3 post-reorg blocks on node0 (the reorged node) to height 215.
        self.log.info("Mining +3 post-reorg blocks on node0 to height 215")
        self.nodes[0].generate(3)
        sync_blocks(self.nodes, timeout=120)

        tip_215 = self.nodes[0].getbestblockhash()
        for idx, node in enumerate(self.nodes):
            assert_equal(node.getblockcount(), 215)
            assert_equal(node.getbestblockhash(), tip_215)
            assert_equal(node.getblockheader(tip_215)['version'], 12)
            self.log.info("Node %d synced at height 215 (version 12)", idx)


if __name__ == '__main__':
    ConsensusChaosReorgTest().main()
