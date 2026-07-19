
let ws              = null;
let activePeerOnion = null;
let activeGroupId   = null;
let pendingOnion    = null;
let pendingContactName = null;
let myOnion         = null;
let html5QrCode     = null;
let currentManagingOnion = null;
const onlineStatuses = {};
const lastPingTimes = {};
const pingIntervals = {};

const contacts = [];
const groups = [];
