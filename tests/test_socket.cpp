#include <gtest/gtest.h>

#include "hpserver/net/socket.hpp"

using hpserver::net::Socket;

TEST(SocketTest, DefaultConstructedIsInvalid) {
    Socket s;
    EXPECT_FALSE(s.isValid());
    EXPECT_EQ(s.fd(), -1);
}

TEST(SocketTest, MoveTransfersOwnership) {
    auto listener = Socket::listenTcp("127.0.0.1", 0);  // port 0 = OS picks
    EXPECT_TRUE(listener.isValid());
    int fd = listener.fd();

    Socket moved = std::move(listener);
    EXPECT_TRUE(moved.isValid());
    EXPECT_EQ(moved.fd(), fd);
    EXPECT_FALSE(listener.isValid());
}

TEST(SocketTest, ListenOnEphemeralPortSucceeds) {
    EXPECT_NO_THROW({
        auto s = Socket::listenTcp("127.0.0.1", 0);
        EXPECT_TRUE(s.isValid());
    });
}
