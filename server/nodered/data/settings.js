// Node-RED settings for the smart bin server. Secrets come from environment variables (server/.env).
const adminHash = process.env.NODE_RED_ADMIN_PASSWORD_HASH;

module.exports = {
    uiPort: process.env.PORT || 1880,
    flowFile: 'flows.json',
    flowFilePretty: true,

    // flows_cred.json only holds ${ENV} placeholders, so it is kept in plain text and versioned.
    credentialSecret: false,

    // Editor login is enabled when a bcrypt hash is provided (see .env.example).
    adminAuth: adminHash ? {
        type: 'credentials',
        users: [{ username: 'admin', password: adminHash, permissions: '*' }],
    } : undefined,

    diagnostics: { enabled: false },
    logging: { console: { level: 'info', metrics: false, audit: false } },
    editorTheme: {
        projects: { enabled: false },
        tours: false,
    },
    functionExternalModules: false,
};
